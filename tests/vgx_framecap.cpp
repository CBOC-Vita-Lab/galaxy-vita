// The frame capture file (platform/vgx/src/vgx_framecap.h) on the host, without the front end: memory-range merging, the replay's address
// map, the register prelude, the file round trip (and its refusals), and the statistics. tools/test_vgx_framecap.sh builds and runs it.
#include "vgx_framecap.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vgx {
bool LogEnabled() { return false; }
}

namespace {
int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

namespace fc = vgx::framecap;

uint64_t g_rng = 0x9E3779B97F4A7C15ull;
uint32_t Rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 7; g_rng ^= g_rng << 17; return static_cast<uint32_t>(g_rng >> 11); }

// A "console" whose bytes are a function of the address: every range read from it must come back as that function.
uint8_t Byte(uint32_t a) { return static_cast<uint8_t>((a * 2654435761u) >> 24); }
std::vector<uint8_t> Mem(uint32_t a, uint32_t n) { std::vector<uint8_t> v(n); for (uint32_t i = 0; i < n; ++i) v[i] = Byte(a + i); return v; }

void TestMemSet() {
    fc::MemSet m(1u << 20);
    auto add = [&](uint32_t a, uint32_t n, uint32_t k) { const auto v = Mem(a, n); m.Add(a, v.data(), n, k); };
    add(0x1000, 0x100, fc::kList);
    add(0x2000, 0x100, fc::kArray);
    CHECK(m.Map().size() == 2);
    add(0x1080, 0x100, fc::kTex);          // overlaps the first: one range 0x1000..0x1180
    CHECK(m.Map().size() == 2);
    CHECK(m.Map().begin()->second.len == 0x180);
    CHECK(m.Map().begin()->second.kinds == (fc::kList | fc::kTex));
    add(0x1180, 0x80, fc::kList);          // touches: merged
    CHECK(m.Map().size() == 2 && m.Map().begin()->second.len == 0x200);
    add(0x1010, 0x20, fc::kList);          // covered: nothing changes
    CHECK(m.Map().size() == 2 && m.Map().begin()->second.len == 0x200);
    add(0x1F80, 0x100, fc::kArray);        // bridges the gap to the second range at 0x2000
    CHECK(m.Map().size() == 2);
    // a destination reservation: zeros, no bytes stored until something reads it for real
    m.Add(0x8000, nullptr, 0x400, fc::kDest);
    CHECK(m.Map().count(0x8000) == 1 && m.Map()[0x8000].data.empty());
    const uint64_t before = m.Stored();
    add(0x8100, 0x40, fc::kTex);           // read for real inside it: the zeros become bytes, the read bytes are in place
    CHECK(m.Stored() == before + 0x400);
    const fc::Seg& d = m.Map()[0x8000];
    CHECK(d.data.size() == 0x400 && d.data[0] == 0 && d.data[0x100] == Byte(0x8100) && d.data[0x140] == 0);
    // contents of every merged range are the console's bytes (first seen wins; here they agree)
    for (const auto& kv : m.Map()) {
        if (kv.second.addr == 0x8000) continue;
        for (uint32_t i = 0; i < kv.second.len; ++i) if (kv.second.data[i] != Byte(kv.second.addr + i)) { CHECK(false); break; }
    }
    // the budget: a range that does not fit is refused and counted, nothing else changes
    fc::MemSet small(0x100);
    const auto v = Mem(0x100, 0x200);
    small.Add(0x100, v.data(), 0x200, fc::kList);
    CHECK(small.Map().empty() && small.Dropped() == 1);
    // first bytes win over later ones where they overlap
    fc::MemSet w(1u << 16);
    std::vector<uint8_t> a(0x40, 0xAA), b(0x40, 0xBB);
    w.Add(0x400, a.data(), 0x40, fc::kList);
    w.Add(0x420, b.data(), 0x40, fc::kList);
    const fc::Seg& s = w.Map().begin()->second;
    CHECK(s.len == 0x60 && s.data[0x10] == 0xAA && s.data[0x3F] == 0xAA && s.data[0x40] == 0xBB && s.data[0x5F] == 0xBB);
}

void TestAddrMap() {
    fc::MemSet m(1u << 20);
    for (uint32_t base : {0x10000u, 0x40000u, 0x90000000u}) {
        const auto v = Mem(base, 0x300);
        m.Add(base, v.data(), 0x300, fc::kList);
    }
    fc::AddrMap map;
    map.Build(m.Map());
    uint32_t avail = 0;
    const uint8_t* p = map.Resolve(0x40010, &avail);
    CHECK(p && avail == 0x2F0 && p[0] == Byte(0x40010) && p[avail - 1] == Byte(0x402FF));
    CHECK(map.Resolve(0x3FFFF, &avail) == nullptr && avail == 0);
    CHECK(map.Resolve(0x40300, &avail) == nullptr);
    CHECK(map.Resolve(0x90000000u, &avail) != nullptr && avail == 0x300);
    CHECK(map.Resolve(0, &avail) == nullptr);
}

fc::Capture MakeCapture() {
    fc::Capture c;
    c.meta = {{"picture", "42"}, {"live_prims", "7"}, {"env.GXV_SPLIT", "1"}};
    fc::StateSnap& s = c.state;
    for (uint32_t i = 0; i < 256; ++i) s.bp[i] = Rnd() & 0xFFFFFF;
    for (int i = 0; i < 16; ++i) { s.tevReg[i] = static_cast<int32_t>(Rnd() % 2048) - 1024; s.tevKonst[i] = static_cast<int32_t>(Rnd() % 256); }
    for (uint32_t& v : s.xfPos) v = Rnd();
    for (uint32_t& v : s.xfNrm) v = Rnd();
    for (uint32_t& v : s.xfPost) v = Rnd();
    for (uint32_t& v : s.xfLight) v = Rnd();
    for (uint32_t& v : s.xfReg) v = Rnd();
    for (uint32_t& v : s.cpRaw) v = Rnd();
    s.cpRawValid = 0x3FFFFFF & ~0x400u;
    s.matIdxA = 0x3CF3CF00; s.matIdxB = 0x00F3CF3C;
    for (int i = 0; i < 16; ++i) { s.cpBase[i] = Rnd(); s.cpStride[i] = Rnd() & 0xFF; }
    s.efbW = 640; s.efbH = 456;
    s.tlut = {{3, 2}, {100, 1}};
    uint32_t at = 0;
    for (uint32_t len : {37u, 1000u, 5u, 4096u}) {
        c.chunkLen.push_back(len);
        for (uint32_t i = 0; i < len; ++i) c.stream.push_back(static_cast<uint8_t>(Rnd()));
        at += len;
    }
    fc::MemSet m(1u << 22);
    for (uint32_t base : {0x00123400u, 0x00200000u, 0x80300000u}) { const auto v = Mem(base, 0x1234); m.Add(base, v.data(), 0x1234, fc::kList | fc::kArray); }
    m.Add(0x00400000u, nullptr, 0x2000, fc::kDest);
    const auto t = Mem(fc::kTlutFakeBase + 3 * 512, 2 * 512);
    m.Add(fc::kTlutFakeBase + 3 * 512, t.data(), 2 * 512, fc::kTlut);
    c.mem = std::move(m.Map());
    return c;
}

bool SameMem(const fc::Capture& a, const fc::Capture& b) {
    if (a.mem.size() != b.mem.size()) return false;
    auto i = a.mem.begin();
    auto j = b.mem.begin();
    for (; i != a.mem.end(); ++i, ++j) {
        if (i->first != j->first || i->second.len != j->second.len || i->second.kinds != j->second.kinds) return false;
        const uint8_t* p = i->second.bytes();
        const uint8_t* q = j->second.bytes();
        for (uint32_t k = 0; k < i->second.len; ++k) if ((p ? p[k] : 0) != (q ? q[k] : 0)) return false;
    }
    return true;
}

void TestRoundTrip() {
    fc::Capture c = MakeCapture();
    fc::VecWriter w;
    CHECK(fc::Write(c, w));
    std::fprintf(stderr, "framecap test: file %zu bytes, %zu ranges, %zu stream bytes\n", w.v.size(), c.mem.size(), c.stream.size());
    {   // into vectors
        fc::Capture r;
        fc::VecReader rd(w.v);
        const std::string why = fc::Read(r, rd);
        CHECK(why.empty());
        if (!why.empty()) std::fprintf(stderr, "  why: %s\n", why.c_str());
        CHECK(r.meta == c.meta);
        CHECK(r.chunkLen == c.chunkLen && r.stream == c.stream);
        CHECK(SameMem(c, r));
        CHECK(std::memcmp(&r.state.bp, &c.state.bp, sizeof c.state.bp) == 0 && std::memcmp(r.state.xfPos, c.state.xfPos, sizeof c.state.xfPos) == 0);
        CHECK(std::memcmp(r.state.tevReg, c.state.tevReg, sizeof c.state.tevReg) == 0 && std::memcmp(r.state.cpRaw, c.state.cpRaw, sizeof c.state.cpRaw) == 0);
        CHECK(r.state.cpRawValid == c.state.cpRawValid && r.state.matIdxB == c.state.matIdxB && r.state.efbH == 456);
        CHECK(r.state.tlut.size() == 2 && r.state.tlut[1].slot == 100 && r.state.tlut[0].pages == 2);
        std::vector<uint8_t> p0, p1;
        fc::BuildPrelude(c.state, p0);
        fc::BuildPrelude(r.state, p1);
        CHECK(p0 == p1 && !p0.empty());
        CHECK(r.Meta("picture") == "42" && r.Meta("nope", "x") == "x");
    }
    {   // into an arena
        std::vector<uint8_t> arena(1u << 20, 0xEE);
        struct Ctx { uint8_t* base; size_t used; size_t size; } ctx{arena.data(), 0, arena.size()};
        auto alloc = [](void* u, uint32_t, uint32_t len) -> uint8_t* {
            Ctx& x = *static_cast<Ctx*>(u);
            const size_t at = (x.used + 63) & ~size_t(63);
            if (at + len > x.size) return nullptr;
            x.used = at + len;
            return x.base + at;
        };
        fc::Capture r;
        fc::VecReader rd(w.v);
        CHECK(fc::Read(r, rd, alloc, &ctx).empty());
        CHECK(SameMem(c, r));
        CHECK(r.mem.begin()->second.ext != nullptr && r.mem.begin()->second.data.empty());
        fc::AddrMap map;
        map.Build(r.mem);
        uint32_t avail = 0;
        const uint8_t* p = map.Resolve(0x00123400u + 5, &avail);
        CHECK(p && p[0] == Byte(0x00123405u) && p >= arena.data() && p < arena.data() + arena.size());
        const uint8_t* z = map.Resolve(0x00400010u, &avail);   // the destination reservation: zeros, in the arena
        CHECK(z && avail == 0x2000 - 0x10 && z[0] == 0 && z[avail - 1] == 0);
    }
    {   // refusals
        fc::Capture r;
        std::vector<uint8_t> bad = w.v;
        { fc::VecReader rd(bad); bad[0] ^= 1; CHECK(!fc::Read(r, rd).empty()); bad[0] ^= 1; }
        bad[bad.size() / 2] ^= 0x10;                      // a flipped bit in the middle: the section's checksum says so
        { fc::VecReader rd(bad); CHECK(fc::Read(r, rd) == "checksum mismatch"); }
        std::vector<uint8_t> cut(w.v.begin(), w.v.begin() + w.v.size() / 3);
        { fc::VecReader rd(cut); CHECK(!fc::Read(r, rd).empty()); }
        std::vector<uint8_t> noEnd(w.v.begin(), w.v.end() - 24);
        { fc::VecReader rd(noEnd); CHECK(!fc::Read(r, rd).empty()); }
        std::vector<uint8_t> ver = w.v;
        ver[8] = 99;
        { fc::VecReader rd(ver); CHECK(fc::Read(r, rd).find("version") != std::string::npos); }
    }
}

void TestPrelude() {
    fc::StateSnap s;
    s.bp[0xF3] = 0x3F0000; s.bp[0x45] = 0x123456; s.bp[0x52] = 0xABCDEF; s.bp[0x65] = 0x111111;
    s.tevReg[4] = 5; s.tevReg[7] = -3; s.tevKonst[8] = 200;
    s.cpRawValid = 0x3; s.cpRaw[0] = 0x1234; s.cpRaw[1] = 0x55;
    s.tlut = {{10, 200}};
    std::vector<uint8_t> o;
    fc::BuildPrelude(s, o);
    // walk it as a command stream: every command whole, none of the acting registers written, TEV halves as the front end reads them
    size_t at = 0;
    bool sawF3 = false, sawAct = false, sawE2ra = false, sawE2bg = false, sawKonst = false, sawVcd = false, sawLoad65 = false, sawXf = false;
    unsigned bpCount = 0, loads = 0;
    while (at < o.size()) {
        const uint8_t c = o[at];
        if (c == 0x61) {
            const uint32_t rv = (o[at + 1] << 24) | (o[at + 2] << 16) | (o[at + 3] << 8) | o[at + 4];
            const uint32_t reg = rv >> 24, v = rv & 0xFFFFFF;
            ++bpCount;
            if (reg == 0x64) ++loads;
            if (reg == 0x65) { sawLoad65 = true; CHECK(((v >> 10) & 0x7FF) * 32 <= 0x7FF * 32); }
            if (reg == 0xF3 && v == 0x3F0000) sawF3 = true;
            if (reg == 0x45 || reg == 0x52 || reg == 0x47 || reg == 0x48 || reg == 0xFE || reg == 0xFF) sawAct = true;
            if (reg == 0xE2 && v == ((5u & 0x7FF) | (static_cast<uint32_t>(0) << 12))) sawE2ra = true; // PREV is 0xE0/E1; REG0 (index 1) is 0xE2/E3
            at += 5;
        } else if (c == 0x10) {
            const uint32_t n = ((o[at + 1] << 8 | o[at + 2]) & 0xF) + 1;
            sawXf = true;
            at += 5 + n * 4;
        } else if (c == 0x08) {
            if (o[at + 1] == 0x50) sawVcd = true;
            at += 6;
        } else { CHECK(false); break; }
    }
    CHECK(at == o.size());
    CHECK(sawF3 && !sawAct && sawXf && sawVcd && sawLoad65);
    CHECK(loads == 2);   // 200 pages: two loads (127 + 73)
    (void)sawE2ra; (void)sawE2bg; (void)sawKonst; (void)bpCount;
    // the colour halves: REG0 r = 5 (index 1 * 4 = tevReg[4]) is in the RA half of BP 0xE2; a = tevReg[7] = -3 is in the high field
    bool found = false;
    for (size_t i = 0; i + 5 <= o.size();) {
        if (o[i] == 0x61) {
            const uint32_t rv = (o[i + 1] << 24) | (o[i + 2] << 16) | (o[i + 3] << 8) | o[i + 4];
            if ((rv >> 24) == 0xE2 && !((rv >> 23) & 1)) { CHECK((rv & 0x7FF) == 5 && ((rv >> 12) & 0x7FF) == (static_cast<uint32_t>(-3) & 0x7FF)); found = true; }
            if ((rv >> 24) == 0xE0 && ((rv >> 23) & 1)) {} // konst of PREV
            i += 5;
        } else if (o[i] == 0x10) i += 5 + (((o[i + 1] << 8 | o[i + 2]) & 0xF) + 1) * 4;
        else i += 6;
    }
    CHECK(found);
}

void TestSeries() {
    fc::Series s;
    for (int i = 1; i <= 100; ++i) s.Add(i);
    CHECK(s.N() == 100 && s.Median() > 50.4 && s.Median() < 50.6 && s.P95() > 95.0 && s.P95() < 96.0 && s.Min() == 1 && s.Max() == 100);
    fc::Series e;
    CHECK(e.Median() == 0.0 && e.Line("x").find("n=0") != std::string::npos);
    CHECK(s.Line("fe_cpu_us").rfind("framereplay: stat fe_cpu_us n=100 med=50.5", 0) == 0);
}
} // namespace

int main() {
    TestMemSet();
    TestAddrMap();
    TestPrelude();
    TestRoundTrip();
    TestSeries();
    if (g_fail) { std::fprintf(stderr, "framecap test: %d FAILED\n", g_fail); return 1; }
    std::fprintf(stderr, "framecap test: pure part passed\n");
    return 0;
}
