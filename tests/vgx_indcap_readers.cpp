// Differential proof and focused host benchmark for vgx_indcap_readers.h.
#include "vgx_indcap_readers.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

using namespace vgx;
namespace iv = vgx::indcapvis;

namespace {
uint64_t g_checks = 0;
uint64_t g_failures = 0;

#define CHECK(expr) do { \
    ++g_checks; \
    if (!(expr)) { \
        ++g_failures; \
        if (g_failures <= 20) std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
    } \
} while (0)

size_t OldNextReader(const CmdBuf& buf, size_t from, uint32_t id) {
    const size_t n = buf.cmds.size();
    for (size_t j = from; j < n; ++j) {
        const Cmd& x = buf.cmds[j];
        if (x.type == CMD_DRAW) {
            const DrawRec& d = buf.draws[x.arg];
            for (int m = 0; m < 8; ++m)
                if ((d.texMask & (1u << m)) && d.tex[m].texId == id) return j;
        } else if (x.type == CMD_COPY_TEX) {
            const CopyTexCmd& c = buf.copyTex[x.arg];
            if (c.srcTex == id) return j;
            if (c.texId == id && !c.skip) return n;
        } else if ((x.type == CMD_TEX_FREE && x.arg == id) ||
                   (x.type == CMD_TEX_UPLOAD && buf.uploads[x.arg].texId == id)) {
            return n;
        }
    }
    return n;
}

iv::Verdict OldClassifyReaders(const CmdBuf& buf, size_t first, uint32_t id, const iv::Facts& facts) {
    std::vector<iv::Reader> readers;
    for (size_t j = first; j < buf.cmds.size(); ++j) {
        const Cmd& x = buf.cmds[j];
        if (x.type == CMD_DRAW) {
            const DrawRec& d = buf.draws[x.arg];
            for (int m = 0; m < 8; ++m) {
                if ((d.texMask & (1u << m)) && d.tex[m].texId == id) {
                    iv::Reader r;
                    r.occ = d.occ != 0;
                    r.exX = d.exX; r.exY = d.exY; r.exW = d.exW; r.exH = d.exH;
                    r.scX = d.rs.scX; r.scY = d.rs.scY; r.scW = d.rs.scW; r.scH = d.rs.scH;
                    readers.push_back(r);
                    break;
                }
            }
        } else if (x.type == CMD_COPY_TEX) {
            const CopyTexCmd& c = buf.copyTex[x.arg];
            if (c.srcTex == id) {
                iv::Reader r;
                r.atlas = true;
                readers.push_back(r);
            } else if (c.texId == id && !c.skip) {
                break;
            }
        } else if ((x.type == CMD_TEX_FREE && x.arg == id) ||
                   (x.type == CMD_TEX_UPLOAD && buf.uploads[x.arg].texId == id)) {
            break;
        }
    }
    return iv::Decide(readers.data(), static_cast<int>(readers.size()), facts);
}

void AddDraw(CmdBuf& b, const DrawRec& d) {
    b.draws.push_back(d);
    b.cmds.push_back(Cmd{CMD_DRAW, static_cast<uint32_t>(b.draws.size() - 1)});
}
void AddCopy(CmdBuf& b, uint32_t src, uint32_t dst, bool skip = false) {
    CopyTexCmd c;
    c.srcTex = src;
    c.texId = dst;
    c.skip = skip;
    b.copyTex.push_back(c);
    b.cmds.push_back(Cmd{CMD_COPY_TEX, static_cast<uint32_t>(b.copyTex.size() - 1)});
}
void AddUpload(CmdBuf& b, uint32_t id) {
    TexUpload u;
    u.texId = id;
    b.uploads.push_back(std::move(u));
    b.cmds.push_back(Cmd{CMD_TEX_UPLOAD, static_cast<uint32_t>(b.uploads.size() - 1)});
}
void AddFree(CmdBuf& b, uint32_t id) { b.cmds.push_back(Cmd{CMD_TEX_FREE, id}); }

struct Rng {
    uint32_t s = 0x7A31C59Du;
    uint32_t Next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int Range(int lo, int hi) { return lo + static_cast<int>(Next() % static_cast<uint32_t>(hi - lo + 1)); }
};

DrawRec RandomDraw(Rng& rng, uint32_t id) {
    DrawRec d;
    d.texMask = static_cast<uint8_t>(rng.Next());
    for (int m = 0; m < 8; ++m) d.tex[m].texId = static_cast<uint32_t>(rng.Range(1, 23));
    if ((rng.Next() & 3u) != 0) {
        const int slot = rng.Range(0, 7);
        d.texMask |= static_cast<uint8_t>(1u << slot);
        d.tex[slot].texId = id;
    }
    d.occ = static_cast<uint8_t>(rng.Next() & 1u);
    d.exX = static_cast<int16_t>(rng.Range(-1100, 1100));
    d.exY = static_cast<int16_t>(rng.Range(-700, 700));
    d.exW = static_cast<int16_t>(rng.Range(-4, 320));
    d.exH = static_cast<int16_t>(rng.Range(-4, 200));
    d.rs.scX = static_cast<int16_t>(rng.Range(-1100, 1100));
    d.rs.scY = static_cast<int16_t>(rng.Range(-700, 700));
    d.rs.scW = static_cast<int16_t>(rng.Range(-4, 320));
    d.rs.scH = static_cast<int16_t>(rng.Range(-4, 200));
    return d;
}

void AddRandomCommand(CmdBuf& b, Rng& rng, uint32_t id) {
    switch (rng.Next() % 6) {
    case 0: case 1: case 2: AddDraw(b, RandomDraw(rng, id)); break;
    case 3: AddCopy(b, rng.Range(1, 23), rng.Range(1, 23), (rng.Next() & 1u) != 0); break;
    case 4: AddUpload(b, static_cast<uint32_t>(rng.Range(1, 23))); break;
    default: AddFree(b, static_cast<uint32_t>(rng.Range(1, 23))); break;
    }
}

std::array<iv::Facts, 64> AllFacts() {
    std::array<iv::Facts, 64> result{};
    for (unsigned bits = 0; bits < result.size(); ++bits) {
        iv::Facts& f = result[bits];
        f.efbW = (bits & 1u) ? 960 : 640;
        f.efbH = (bits & 2u) ? 544 : 456;
        f.overscan = (bits & 4u) != 0;
        f.held = (bits & 8u) != 0;
        f.pairing = (bits & 16u) != 0;
        f.cut = (bits & 32u) != 0;
        f.shape = (bits & 1u) && (bits & 2u); // include independent shape cases below too
        f.prevcap = (bits & 8u) && (bits & 16u);
    }
    // Include all independent combinations of the six classification flags.
    for (unsigned bits = 0; bits < 64; ++bits) {
        iv::Facts& f = result[bits];
        f.overscan = (bits & 1u) != 0;
        f.held = (bits & 2u) != 0;
        f.pairing = (bits & 4u) != 0;
        f.cut = (bits & 8u) != 0;
        f.shape = (bits & 16u) != 0;
        f.prevcap = (bits & 32u) != 0;
    }
    return result;
}

void CheckBuffer(const CmdBuf& b, uint32_t id) {
    const size_t n = b.cmds.size();
    const std::array<size_t, 5> starts = {0, n / 3, n / 2, n ? n - 1 : 0, n};
    for (size_t from : starts) CHECK(iv::NextReader(b, from, id) == OldNextReader(b, from, id));
    const size_t first = iv::NextReader(b, 0, id);
    for (const iv::Facts& f : AllFacts())
        CHECK(iv::ClassifyReaders(b, first, id, f) == OldClassifyReaders(b, first, id, f));
}

void DeterministicCases() {
    constexpr uint32_t id = 7;
    {
        CmdBuf b;
        DrawRec d;
        d.texMask = 1u << 7;
        d.tex[7].texId = id;
        AddDraw(b, d);
        AddFree(b, id);
        CHECK(iv::NextReader(b, 0, id) == 0); // highest texture map
        CheckBuffer(b, id);
    }
    {
        CmdBuf b;
        AddCopy(b, id, 12); // atlas sampling is a reader
        AddDraw(b, DrawRec{});
        CHECK(iv::NextReader(b, 0, id) == 0);
        iv::Facts f; f.efbW = 640; f.efbH = 456;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_ATLAS);
        CheckBuffer(b, id);
    }
    {
        CmdBuf b;
        AddCopy(b, 3, id, true); // skipped destination overwrite is not a lifetime barrier
        DrawRec d; d.texMask = 1; d.tex[0].texId = id;
        AddDraw(b, d);
        AddCopy(b, 5, id, false); // non-skipped overwrite terminates the old value
        d.occ = 1;
        AddDraw(b, d);
        CHECK(iv::NextReader(b, 0, id) == 1);
        CHECK(iv::NextReader(b, 2, id) == b.cmds.size());
        CheckBuffer(b, id);
    }
    {
        CmdBuf b;
        AddCopy(b, id, id, false); // the copy reads before it overwrites
        CHECK(iv::NextReader(b, 0, id) == 0);
        iv::Facts f; f.efbW = 640; f.efbH = 456;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_ATLAS);
        CheckBuffer(b, id);
    }
    for (bool upload : {false, true}) {
        CmdBuf b;
        if (upload) AddUpload(b, id); else AddFree(b, id);
        DrawRec d; d.texMask = 1u << 7; d.tex[7].texId = id;
        AddDraw(b, d);
        CHECK(iv::NextReader(b, 0, id) == b.cmds.size());
        CheckBuffer(b, id);
    }
    {
        CmdBuf b;
        DrawRec invisible;
        invisible.texMask = 1u << 7; invisible.tex[7].texId = id;
        invisible.exX = 1200; invisible.exY = 0; invisible.exW = 20; invisible.exH = 20;
        invisible.rs.scX = 0; invisible.rs.scY = 0; invisible.rs.scW = 40; invisible.rs.scH = 40;
        AddDraw(b, invisible);
        DrawRec visible = invisible; visible.exX = 20;
        AddDraw(b, visible);
        AddCopy(b, id, 4);
        iv::Facts f; f.efbW = 640; f.efbH = 456;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_VISIBLE); // cannot stop at an invisible reader
        visible.occ = 1;
        b.draws[1] = visible;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_OCC);
        CheckBuffer(b, id);
    }
    {
        CmdBuf b;
        DrawRec d;
        d.texMask = 1u << 7; d.tex[7].texId = id;
        d.exX = 800; d.exY = 0; d.exW = 8; d.exH = 8;
        d.rs.scX = 900; d.rs.scY = 0; d.rs.scW = 8; d.rs.scH = 8;
        AddDraw(b, d);
        iv::Facts f; f.efbW = 640; f.efbH = 456; f.held = true;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_HELD); // held is final, after all readers
        f.overscan = true;
        CHECK(iv::ClassifyReaders(b, 0, id, f) == iv::V_VISIBLE);
        for (unsigned flag = 0; flag < 4; ++flag) {
            f = iv::Facts{}; f.efbW = 640; f.efbH = 456;
            if (flag == 0) f.prevcap = true;
            if (flag == 1) f.shape = true;
            if (flag == 2) f.pairing = true;
            if (flag == 3) f.cut = true;
            const iv::Verdict expected[] = {iv::V_PREVCAP, iv::V_SHAPE, iv::V_PAIR, iv::V_CUT};
            CHECK(iv::ClassifyReaders(b, 0, id, f) == expected[flag]);
        }
        CheckBuffer(b, id);
    }
}

uint32_t OldChannels(const DrawRec& d, uint32_t id, const std::vector<const ShaderSource*>& sources) {
    uint32_t need = 0;
    for (int m = 0; m < 8; ++m) {
        if (!(d.texMask & (1u << m)) || d.tex[m].texId != id) continue;
        const uint32_t channels = d.fsId < sources.size() && sources[d.fsId] ? sources[d.fsId]->texChan : 0xFFFFFFFFu;
        need |= (channels >> (4 * m)) & 0xFu;
    }
    return need;
}

// The pre-refactor reader walk, with the skipped-copy lifetime condition corrected.
bool ReferenceCanHandOver(const CmdBuf& b, size_t from, uint32_t id, uint32_t valid,
                          const std::vector<const ShaderSource*>& sources) {
    uint32_t need = 0;
    for (size_t j = from; j < b.cmds.size(); ++j) {
        const Cmd& x = b.cmds[j];
        if (x.type == CMD_DRAW) {
            need |= OldChannels(b.draws[x.arg], id, sources);
        } else if (x.type == CMD_COPY_TEX) {
            const CopyTexCmd& y = b.copyTex[x.arg];
            if (y.srcTex == id) need |= 0xFu;
            else if (y.texId == id && !y.skip) break;
        } else if ((x.type == CMD_TEX_FREE && x.arg == id) ||
                   (x.type == CMD_TEX_UPLOAD && b.uploads[x.arg].texId == id)) {
            break;
        }
        if (need & ~valid) return false;
    }
    return (need & ~valid) == 0;
}

// HEAD's MarkSwapCopies stop condition (destination id, without checking skip).
bool HeadCanHandOver(const CmdBuf& b, size_t from, uint32_t id, uint32_t valid,
                     const std::vector<const ShaderSource*>& sources) {
    uint32_t need = 0;
    for (size_t j = from; j < b.cmds.size(); ++j) {
        const Cmd& x = b.cmds[j];
        if (x.type == CMD_DRAW) need |= OldChannels(b.draws[x.arg], id, sources);
        else if (x.type == CMD_COPY_TEX) {
            const CopyTexCmd& y = b.copyTex[x.arg];
            if (y.srcTex == id) need |= 0xFu;
            else if (y.texId == id) break;
        } else if ((x.type == CMD_TEX_FREE && x.arg == id) ||
                   (x.type == CMD_TEX_UPLOAD && b.uploads[x.arg].texId == id)) break;
        if (need & ~valid) return false;
    }
    return (need & ~valid) == 0;
}

void ChannelAndHandoverCases() {
    constexpr uint32_t id = 7;
    ShaderSource shader;
    ShaderSource alphaShader;
    shader.texChan = 0x7u; // RGB
    alphaShader.texChan = 0x8u;
    std::vector<const ShaderSource*> sources{&shader, nullptr, &alphaShader};
    {
        CmdBuf b;
        DrawRec d; d.fsId = 0; d.texMask = 1; d.tex[0].texId = id;
        AddDraw(b, d);
        CHECK(iv::Channels(d, id, sources) == 0x7u);
        CHECK(iv::CanHandOver(b, 0, id, 0x7u, sources)); // RGBA texture with unchanged RGB rows
        CHECK(!iv::CanHandOver(b, 0, id, 0x3u, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0x7u, sources) == ReferenceCanHandOver(b, 0, id, 0x7u, sources));
    }
    {
        CmdBuf b;
        DrawRec d; d.fsId = 0; d.texMask = (1u << 0) | (1u << 7);
        d.tex[0].texId = id; d.tex[7].texId = id;
        shader.texChan = 0x1u | (0x8u << 28); // unit 0 reads R; unit 7 reads A
        AddDraw(b, d);
        CHECK(iv::Channels(d, id, sources) == 0x9u); // both bindings, including map 7
        CHECK(!iv::CanHandOver(b, 0, id, 0x7u, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0x9u, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0x9u, sources) == ReferenceCanHandOver(b, 0, id, 0x9u, sources));
    }
    {
        CmdBuf b;
        DrawRec d; d.fsId = 1; d.texMask = 1; d.tex[0].texId = id;
        AddDraw(b, d);
        CHECK(iv::Channels(d, id, sources) == 0xFu); // absent shader is conservative
        CHECK(!iv::CanHandOver(b, 0, id, 0x7u, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0xFu, sources));
    }
    {
        CmdBuf b;
        AddCopy(b, 12, id, true); // not a lifetime barrier; later alpha still belongs to this texture
        DrawRec d; d.fsId = 0; d.texMask = 1; d.tex[0].texId = id;
        shader.texChan = 0x8u;
        AddDraw(b, d);
        CHECK(!iv::CanHandOver(b, 0, id, 0x7u, sources));
        CHECK(!ReferenceCanHandOver(b, 0, id, 0x7u, sources));
        CHECK(HeadCanHandOver(b, 0, id, 0x7u, sources)); // regression: HEAD stopped at skipped destination
    }
    {
        CmdBuf b;
        DrawRec rgb; rgb.fsId = 0; rgb.texMask = 1; rgb.tex[0].texId = id;
        shader.texChan = 0x1u;
        AddDraw(b, rgb);
        AddCopy(b, 12, id, false); // real overwrite ends this value's lifetime
        DrawRec alpha = rgb; alpha.fsId = 2; alpha.texMask = 1;
        AddDraw(b, alpha);
        CHECK(iv::CanHandOver(b, 0, id, 0x7u, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0x7u, sources) == ReferenceCanHandOver(b, 0, id, 0x7u, sources));
    }
    {
        CmdBuf b;
        AddCopy(b, id, id, false); // source is read before the same copy overwrites the destination
        CHECK(iv::NextReader(b, 0, id) == 0);
        CHECK(!iv::CanHandOver(b, 0, id, 0x7u, sources)); // atlas read requires every channel
        CHECK(iv::CanHandOver(b, 0, id, 0xFu, sources));
        CHECK(iv::CanHandOver(b, 0, id, 0xFu, sources) == ReferenceCanHandOver(b, 0, id, 0xFu, sources));
    }
}

void RandomizedDifferential() {
    Rng rng;
    ShaderSource a, c;
    std::vector<const ShaderSource*> sources{&a, nullptr, &c};
    for (int sample = 0; sample < 1400; ++sample) {
        CmdBuf b;
        const uint32_t id = static_cast<uint32_t>(rng.Range(1, 23));
        const int count = rng.Range(1, 140);
        for (int i = 0; i < count; ++i) AddRandomCommand(b, rng, id);
        CheckBuffer(b, id);
        a.texChan = rng.Next();
        c.texChan = rng.Next();
        for (DrawRec& d : b.draws) d.fsId = static_cast<uint16_t>(rng.Range(0, 2));
        const std::array<size_t, 4> starts = {0, b.cmds.size() / 3, b.cmds.size() / 2, b.cmds.size()};
        const std::array<uint32_t, 4> valid = {0u, 7u, 15u, rng.Next() & 0xFu};
        for (size_t from : starts)
            for (uint32_t channels : valid)
                CHECK(iv::CanHandOver(b, from, id, channels, sources) ==
                      ReferenceCanHandOver(b, from, id, channels, sources));
    }
}

CmdBuf BenchmarkBuffer(bool visible) {
    constexpr uint32_t id = 7;
    CmdBuf b;
    for (int i = 0; i < 2; ++i) {
        DrawRec d;
        d.texMask = 0xFF;
        for (int m = 0; m < 8; ++m) d.tex[m].texId = static_cast<uint32_t>(20 + m);
        AddDraw(b, d);
    }
    DrawRec first;
    first.texMask = 1u << 7;
    first.tex[7].texId = id;
    first.exX = visible ? 20 : 1024; first.exY = 20; first.exW = 100; first.exH = 100;
    first.rs.scX = 0; first.rs.scY = 0; first.rs.scW = 640; first.rs.scH = 456;
    AddDraw(b, first); // first visible reader appears near the front
    for (int i = 0; i < 247; ++i) {
        DrawRec d;
        d.texMask = (i % 5) == 0 ? 0x81 : 3;
        for (int m = 0; m < 8; ++m) d.tex[m].texId = static_cast<uint32_t>(30 + (i + m) % 19);
        if ((i % 5) == 0) d.tex[7].texId = id;
        d.exX = (visible && i % 2) ? 100 : 1400; d.exY = 20; d.exW = 40; d.exH = 40;
        d.rs.scX = 0; d.rs.scY = 0; d.rs.scW = 640; d.rs.scH = 456;
        AddDraw(b, d);
    }
    AddFree(b, id);
    return b;
}

volatile uint64_t g_benchSink = 0;
#if defined(__clang__) || defined(__GNUC__)
#define NOINLINE __attribute__((noinline))
inline void CompilerBarrier(const void* p) { asm volatile("" : : "r"(p) : "memory"); }
#else
#define NOINLINE
inline void CompilerBarrier(const void*) {}
#endif

template <typename Fn>
double TimeMicros(Fn&& fn, int iterations) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        CompilerBarrier(&fn);
        g_benchSink += fn();
        CompilerBarrier(&fn);
    }
    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::micro>(end - start).count() / iterations;
}

NOINLINE uint64_t OldWork(const CmdBuf* b, uint32_t id) {
    const size_t first = OldNextReader(*b, 0, id);
    return static_cast<uint64_t>(first) * 17u + OldClassifyReaders(*b, first, id, iv::Facts{640, 456});
}
NOINLINE uint64_t NewWork(const CmdBuf* b, uint32_t id) {
    const size_t first = iv::NextReader(*b, 0, id);
    return static_cast<uint64_t>(first) * 17u + iv::ClassifyReaders(*b, first, id, iv::Facts{640, 456});
}

void Benchmark(bool visible) {
    constexpr uint32_t id = 7;
    constexpr int iterations = 12000;
    const CmdBuf b = BenchmarkBuffer(visible);
    const uint64_t oldResult = OldWork(&b, id), newResult = NewWork(&b, id);
    CHECK(oldResult == newResult);
    const double oldUs = TimeMicros([&] { return OldWork(&b, id); }, iterations);
    const double newUs = TimeMicros([&] { return NewWork(&b, id); }, iterations);
    std::printf("benchmark: %zu commands, 250 draws, %s, %d iterations\n", b.cmds.size(),
                visible ? "visible reader at command 2" : "all readers invisible", iterations);
    std::printf("benchmark: old %.3f us/call, streaming %.3f us/call, ratio %.3fx, sink %llu\n",
                oldUs, newUs, newUs / oldUs, static_cast<unsigned long long>(g_benchSink));
}
} // namespace

int main() {
    DeterministicCases();
    ChannelAndHandoverCases();
    RandomizedDifferential();
    Benchmark(true);
    Benchmark(false);
    std::printf("vgx_indcap_readers: %llu checks, %llu failures\n",
                static_cast<unsigned long long>(g_checks), static_cast<unsigned long long>(g_failures));
    return g_failures ? 1 : 0;
}
