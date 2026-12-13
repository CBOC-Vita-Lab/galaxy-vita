#define TARGET_PC 1 // (port/gx_fifo.h declares the game's FIFO only for the port)
#include "port/ocean_mesh.h" // (the game's writer of the grid packet: Mesh<>::Write)
#undef TARGET_PC
#include "vgx_cmd.h"
#include "vgx_state.h"
#include "vgx_fesplit.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define port_log_summary port_log_summary_drawmemo_stub
#include "vgx_drawmemo_link_stubs.cpp"
#undef port_log_summary

namespace {
constexpr uint32_t kArrayBase[4] = {0x10000, 0x14000, 0x18000, 0x1c000};
constexpr unsigned kUvIndexBase = 64;
std::array<std::vector<uint8_t>, 4> g_uv;
unsigned g_verifyChecks = 0, g_verifyMismatches = 0;
unsigned g_meshVerified = 0, g_meshDiffering = 0, g_meshDifferLines = 0; // (GXV_OCEAN_MESH_FE=2: the front end's own comparison)

uint64_t Hash(const void* p, size_t n, uint64_t h = 1469598103934665603ull) {
    const auto* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

void Word(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v >> 24));
    b.push_back(static_cast<uint8_t>(v >> 16));
    b.push_back(static_cast<uint8_t>(v >> 8));
    b.push_back(static_cast<uint8_t>(v));
}
void Half(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v >> 8));
    b.push_back(static_cast<uint8_t>(v));
}
void F32(std::vector<uint8_t>& b, float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof u);
    Word(b, u);
}
void CP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) {
    b.push_back(0x08); b.push_back(r); Word(b, v);
}
void BP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) {
    b.push_back(0x61); Word(b, (static_cast<uint32_t>(r) << 24) | (v & 0xFFFFFFu));
}

const uint8_t* Resolve(uint32_t addr, uint32_t* avail) {
    for (unsigned i = 0; i < g_uv.size(); ++i) {
        const uint32_t size = static_cast<uint32_t>(g_uv[i].size());
        if (addr >= kArrayBase[i] && addr - kArrayBase[i] < size) {
            const uint32_t offset = addr - kArrayBase[i];
            *avail = size - offset;
            return g_uv[i].data() + offset;
        }
    }
    *avail = 0;
    return nullptr;
}

enum class Case {
    Normal, PositionSeam, Uv0Seam, Uv1Seam, Uv2Seam, Uv3Seam,
    MaterialBefore, MaterialAfter1, MaterialAfter2, MaterialAfter3,
    BadLayout, DepthWrite, BlendDisabled, Wet, Bowl, LateSeam,
    Submerged, WrongAdditive, Bloom, BloomSeam, BloomNoDepth, BloomWrongBlend
};

bool IsBloom(Case c) {
    return c == Case::Bloom || c == Case::BloomSeam || c == Case::BloomNoDepth || c == Case::BloomWrongBlend;
}
unsigned Rows(Case c) {
    return c == Case::Bowl || c == Case::LateSeam || c == Case::Submerged || c == Case::Bloom ? 24 : 4;
}

std::vector<uint8_t> Setup(Case which) {
    std::vector<uint8_t> b;
    const bool bloom = IsBloom(which);
    const bool submerged = which == Case::Submerged || which == Case::WrongAdditive;
    CP(b, 0x50, (1u << 9) | (1u << 13)); // XYZ direct, RGBA8 direct
    CP(b, 0x60, bloom ? 0x0fu : 0xffu);
    CP(b, 0x70, 1u | (4u << 1) | (1u << 13) | (5u << 14) | (1u << 21) | (4u << 22));
    CP(b, 0x80, (1u | (4u << 1)) | ((1u | (4u << 1)) << 9) | ((1u | (4u << 1)) << 18));
    for (unsigned t = 0; t < (bloom ? 2u : 4u); ++t) {
        CP(b, static_cast<uint8_t>(0xA4 + t), kArrayBase[t]);
        CP(b, static_cast<uint8_t>(0xB4 + t), which == Case::BadLayout && t == 2 ? 12 : 8);
    }
    // Wet is the original negative case: three stages but still indirect.
    BP(b, 0x00, bloom ? 0x402 : submerged ? 0x805 : which == Case::Wet ? 0x10805 : 0x10C05);
    BP(b, 0x13, which == Case::MaterialBefore ? 0x271 : 0x270);
    BP(b, 0x40, which == Case::DepthWrite || (bloom && which != Case::BloomNoDepth) ? 0x17 : 7);
    BP(b, 0x41, which == Case::BlendDisabled ? 0 : which == Case::Submerged || which == Case::BloomWrongBlend ? 0x421 :
                bloom || submerged ? 0x4a1 : 1);
    return b;
}

float UvValue(unsigned map, unsigned index, unsigned lane) {
    index -= kUvIndexBase;
    const unsigned column = index / 50;
    const unsigned within = index % 50;
    const float rate = map == 2 ? 0.1f : 0.05f;
    const float coordinate = lane == 0 ? ((within & 1) ? column : column + 1) : within / 2;
    return ((map + 1) * 0.003f) + coordinate * rate;
}
void MakeUvArrays() {
    for (unsigned m = 0; m < g_uv.size(); ++m) {
        g_uv[m].resize(1536 * 8);
        for (unsigned i = 0; i < 1536; ++i) {
            const float s = UvValue(m, i, 0), t = UvValue(m, i, 1);
            std::memcpy(g_uv[m].data() + i * 8, &s, 4);
            std::memcpy(g_uv[m].data() + i * 8 + 4, &t, 4);
        }
    }
}

// GXV_OCEAN_MESH: the same surface as the game's grid packet (form 1) or as the strips of a cut grid (form 2: the original
// vertices of the strips c0..c1-1, points y0..y1 only). 0: the 24 strips.
struct Cut { unsigned c0, c1, y0, y1; };
int g_form = 0;
Cut g_cut = {0, 24, 0, 24};
void GridVertex(std::vector<uint8_t>& b, unsigned x, unsigned y, unsigned index, bool bloom) {
    F32(b, static_cast<float>(x)); F32(b, static_cast<float>(y)); F32(b, static_cast<float>((x + y) & 3));
    b.push_back(static_cast<uint8_t>(x));
    b.push_back(static_cast<uint8_t>(y));
    b.push_back(73);
    b.push_back(255);
    for (unsigned t = 0; t < (bloom ? 2u : 4u); ++t) Half(b, static_cast<uint16_t>(index));
}
void GridStream(std::vector<uint8_t>& b, bool bloom) {
    const Cut c = g_cut;
    const unsigned cols = c.c1 - c.c0 + 1, side = c.y1 - c.y0 + 1;
    if (g_form == 1) {
        // The packet as the game writes it (port/ocean_mesh.h), from a snapshot of the same points.
        b.push_back(0x98);
        Half(b, static_cast<uint16_t>(cols * side));
        static port::ocean::MeshSnapshot snap;
        for (unsigned x = 0; x < 25; ++x) {
            for (unsigned y = 0; y < 25; ++y) {
                port::ocean::MeshPoint& p = snap.p[x * 25 + y];
                p.x = static_cast<float>(x); p.y = static_cast<float>(y); p.z = static_cast<float>((x + y) & 3);
                p.color = (x << 24) | (y << 16) | (73u << 8) | 255u;
            }
        }
        port::ocean::MeshRange r;
        r.c0 = c.c0; r.c1 = c.c1; r.y0 = c.y0; r.y1 = c.y1;
        const size_t at = b.size(), bytes = cols * side * (bloom ? 20u : 24u);
        b.resize(at + bytes);
        uint8_t* const end = bloom ? port::ocean::Mesh<true>::Write(b.data() + at, snap, r, kUvIndexBase)
                                   : port::ocean::Mesh<false>::Write(b.data() + at, snap, r, kUvIndexBase);
        if (end != b.data() + b.size()) std::abort();
        return;
    }
    for (unsigned row = c.c0; row < c.c1; ++row) {
        b.push_back(0x98);
        Half(b, static_cast<uint16_t>(2 * side));
        for (unsigned i = 0; i < 2 * side; ++i)
            GridVertex(b, row + ((i & 1) ? 0 : 1), c.y0 + i / 2, kUvIndexBase + row * 50 + 2 * c.y0 + i, bloom);
    }
}

std::vector<uint8_t> Stream(Case which, size_t* setupBytes) {
    std::vector<uint8_t> b = Setup(which);
    *setupBytes = b.size();
    if (g_form) {
        GridStream(b, IsBloom(which));
        return b;
    }
    if (which == Case::Uv0Seam || which == Case::Uv1Seam || which == Case::Uv2Seam || which == Case::Uv3Seam || which == Case::BloomSeam) {
        const unsigned map = which == Case::BloomSeam ? 1 : static_cast<unsigned>(which) - static_cast<unsigned>(Case::Uv0Seam);
        const unsigned index = kUvIndexBase + 51;
        float changed;
        std::memcpy(&changed, g_uv[map].data() + index * 8, sizeof changed);
        changed += 0.25f;
        std::memcpy(g_uv[map].data() + index * 8, &changed, sizeof changed);
    }
    const unsigned rows = Rows(which);
    for (unsigned row = 0; row < rows; ++row) {
        b.push_back(0x98); // GX_TRIANGLESTRIP, format 0
        Half(b, 50);
        const unsigned base = kUvIndexBase + row * 50;
        for (unsigned i = 0; i < 50; ++i) {
            const unsigned y = i / 2;
            const unsigned x = row + ((i & 1) ? 0 : 1);
            float px = static_cast<float>(x), py = static_cast<float>(y), pz = static_cast<float>((x + y) & 3);
            if (which == Case::PositionSeam && row == 1 && i == 1) px += 0.25f;
            if (which == Case::LateSeam && row == 19 && i == 49) py += 0.25f;
            F32(b, px); F32(b, py); F32(b, pz);
            b.push_back(static_cast<uint8_t>(x));
            b.push_back(static_cast<uint8_t>(y));
            b.push_back(73);
            b.push_back(255);
            const uint16_t index = static_cast<uint16_t>(base + i);
            for (unsigned t = 0; t < (IsBloom(which) ? 2u : 4u); ++t) Half(b, index);
        }
        if ((which == Case::MaterialAfter1 && row == 0) || (which == Case::MaterialAfter2 && row == 1) ||
            (which == Case::MaterialAfter3 && row == 2)) BP(b, 0x41, 0x101);
    }
    return b;
}

bool Drain(const std::vector<uint8_t>& bytes, size_t firstFeed) {
    size_t read = 0;
    if (firstFeed) {
        const uint32_t used = vgx::ProcessStream(bytes.data(), static_cast<uint32_t>(firstFeed), false);
        if (used > firstFeed) return false;
        read = used;
    }
    while (read < bytes.size()) {
        const uint32_t used = vgx::ProcessStream(bytes.data() + read, static_cast<uint32_t>(bytes.size() - read), false);
        if (!used) return false;
        read += used;
    }
    return true;
}

struct Result {
    uint64_t stream = 0, geometry = 0, uniforms = 0;
    uint32_t vertices = 0, triangles = 0, draws = 0;
    bool ok = false;
};

Result Observe(const std::vector<uint8_t>& stream, bool requireUniformsSame, unsigned rows) {
    Result r;
    r.stream = Hash(stream.data(), stream.size());
    vgx::CmdBuf& b = vgx::Pending();
    r.draws = static_cast<uint32_t>(b.draws.size());
    uint64_t gh = 1469598103934665603ull;
    uint64_t uh = 1469598103934665603ull;
    std::array<const uint8_t*, vgx::UB_COUNT> ref{};
    std::array<bool, vgx::UB_COUNT> refSeen{};
    std::array<bool, vgx::UB_COUNT> refPresent{};
    std::array<size_t, vgx::UB_COUNT> refBytes{};
    bool uniformsSame = true;
    bool haveDrawRef = false;
    uint16_t refVs = 0, refFs = 0;
    uint32_t refLayout = 0;
    for (const vgx::DrawRec& d : b.draws) {
        const vgx::VtxLayout layout = vgx::MakeLayout(d.layoutMask);
        r.vertices += d.vtxCount;
        r.triangles += d.idxCount / 3;
        for (uint32_t j = 0; j < d.idxCount; ++j) {
            const uint32_t idx = b.idx[d.idxOffset + j];
            size_t base = b.vtxChunks.empty() ? 0 : b.vtxChunks[d.vchunk];
            const size_t at = base + d.vtxOffset + static_cast<size_t>(idx) * layout.stride;
            if (at + layout.stride > b.vtx.size()) return r;
            gh = Hash(b.vtx.data() + at, layout.stride, gh);
        }
        if (!haveDrawRef) {
            refVs = d.vsId; refFs = d.fsId; refLayout = d.layoutMask;
            haveDrawRef = true;
        } else if (d.vsId != refVs || d.fsId != refFs || d.layoutMask != refLayout) {
            if (requireUniformsSame) uniformsSame = false;
        }
        uh = Hash(&d.vsId, sizeof d.vsId, uh);
        uh = Hash(&d.fsId, sizeof d.fsId, uh);
        uh = Hash(&d.layoutMask, sizeof d.layoutMask, uh);
        for (unsigned block = 0; block < vgx::UB_COUNT; ++block) {
            const uint32_t off = d.ublock[block];
            const bool present = off != vgx::kNoBlock;
            if (!refSeen[block]) {
                refSeen[block] = true;
                refPresent[block] = present;
                if (!present) { const uint8_t marker = 0; uh = Hash(&marker, sizeof marker, uh); continue; }
            } else if (refPresent[block] != present) {
                if (requireUniformsSame) uniformsSame = false;
                continue;
            }
            if (!present) continue;
            if (off >= b.uni.size()) return r;
            size_t blockEnd = b.uni.size();
            for (unsigned other = 0; other < vgx::UB_COUNT; ++other) {
                const uint32_t next = d.ublock[other];
                if (next != vgx::kNoBlock && next > off && next < blockEnd) blockEnd = next;
            }
            const size_t bytes = std::min<size_t>(vgx::kUbSize[block] * sizeof(float), (blockEnd - off) * sizeof(float));
            if (!bytes) return r;
            const uint8_t* data = reinterpret_cast<const uint8_t*>(b.uni.data() + off);
            uh = Hash(data, bytes, uh);
            if (!ref[block]) {
                ref[block] = data;
                refBytes[block] = bytes;
            } else if (refBytes[block] != bytes || std::memcmp(ref[block], data, bytes) != 0) {
                if (requireUniformsSame) uniformsSame = false;
            }
        }
    }
    r.geometry = gh;
    r.uniforms = uh;
    const bool required = !b.draws.empty() && b.draws[0].ublock[vgx::UB_PROJ] != vgx::kNoBlock &&
                         b.draws[0].ublock[vgx::UB_MV] != vgx::kNoBlock && b.draws[0].ublock[vgx::UB_TEXM] != vgx::kNoBlock &&
                         b.draws[0].ublock[vgx::UB_TEV] != vgx::kNoBlock;
    const uint32_t expected = g_form ? (g_cut.c1 - g_cut.c0) * (g_cut.y1 - g_cut.y0) * 2 : rows * 48;
    r.ok = uniformsSame && required && r.triangles == expected;
    return r;
}

bool RunCase(const char* name, size_t feed, Case which, uint32_t expectedVertices, Result* out) {
    vgx::ResetState();
    vgx::CmdBuf& pending = vgx::Pending();
    pending.clear();
    vgx::g.efbW = 640;
    vgx::g.efbH = 456;
    size_t setupBytes = 0;
    MakeUvArrays();
    const std::vector<uint8_t> stream = Stream(which, &setupBytes);
    size_t firstFeed = feed;
    if (feed == 1) firstFeed = setupBytes + 11;
    if (feed == 2) firstFeed = stream.size() - 10;
    if (!Drain(stream, firstFeed)) {
        std::fprintf(stderr, "FAIL: %s ProcessStream made no progress\n", name);
        return false;
    }
    // Pending does not contain the finishing thread's draws until the
    // front end has joined it. Observe immediately before submission.
    static Result* destination;
    static const std::vector<uint8_t>* source;
    static bool checkSame;
    destination = out;
    source = &stream;
    static unsigned rows;
    rows = Rows(which);
    checkSame = which == Case::Normal || rows == 24;
    vgx::FrontPresent(true, [] { *destination = Observe(*source, checkSame, rows); });
    destination = nullptr;
    source = nullptr;
    if (!out->ok || out->vertices != expectedVertices) {
        std::fprintf(stderr, "FAIL: %s output/uniform check draws=%u vertices=%u triangles=%u uniformHash=%016llx\n", name,
                     out->draws, out->vertices, out->triangles, static_cast<unsigned long long>(out->uniforms));
        return false;
    }
    std::printf("case=%s stream=%016llx geometry=%016llx uniforms=%016llx vertices=%u triangles=%u draws=%u\n", name,
                static_cast<unsigned long long>(out->stream), static_cast<unsigned long long>(out->geometry),
                static_cast<unsigned long long>(out->uniforms), out->vertices, out->triangles, out->draws);
    vgx::ResetState();
    return true;
}
}

extern "C" void port_log_summary(const char* fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    unsigned grids = 0, verified = 0, differing = 0;
    if (std::sscanf(line, "ocean-mesh-fe: %u grids, %*u drawn as one grid, %*u as their strips, %*u points (%*u maps, last %*u x %*u); verified %u, differing %u",
                    &grids, &verified, &differing) == 3) {
        g_meshVerified = verified;
        g_meshDiffering = differing;
    }
    if (std::strstr(line, "ocean-mesh-fe: a grid differs")) ++g_meshDifferLines;
    unsigned checks = 0, bad = 0;
    if (std::sscanf(line, "ocean-grid: mode %*d groups %*u strips %*u shared vertices %*u verified %u mismatches %u", &checks, &bad) == 2) {
        g_verifyChecks += checks;
        g_verifyMismatches += bad;
    }
}
extern "C" void port_log(const char*, ...) {}
extern "C" int64_t port_host_time_ns(void) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int64_t port_thread_cpu_us(void) { return port_host_time_ns() / 1000; }
extern "C" void port_vgx2_boost(int) {}

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

int main() {
    MakeUvArrays();
    vgx::GuestHooks hooks{};
    hooks.resolve = Resolve;
    vgx::SetGuestHooks(hooks);
    vgx::split::FrameBegin();
    if (std::getenv("GXV_SPLIT") && vgx::split::g_on != (std::atoi(std::getenv("GXV_SPLIT")) != 0)) {
        std::fprintf(stderr, "FAIL: requested frontend split not active\n");
        return 1;
    }
    const long mode = std::strtol(std::getenv("GXV_OCEAN_GRID") ? std::getenv("GXV_OCEAN_GRID") : "0", nullptr, 10);
    Result full, prefix, tail;
    const uint32_t fullVertices = mode == 1 ? 125 : 200;
    const uint32_t tailVertices = mode == 1 ? 150 : 200;
    if (!RunCase("full", 0, Case::Normal, fullVertices, &full) ||
        !RunCase("prefix-partial", 1, Case::Normal, fullVertices, &prefix) ||
        !RunCase("tail-partial", 2, Case::Normal, tailVertices, &tail)) return 1;
    if (full.geometry != prefix.geometry || full.geometry != tail.geometry || full.uniforms != prefix.uniforms || full.uniforms != tail.uniforms) {
        std::fprintf(stderr, "FAIL: split feeds changed geometry or uniforms\n");
        return 1;
    }
    struct NegativeCase { const char* name; Case kind; uint32_t joined; };
    const NegativeCase cases[] = {
        {"position-seam", Case::PositionSeam, 150},
        {"uv0-seam", Case::Uv0Seam, 150}, {"uv1-seam", Case::Uv1Seam, 150},
        {"uv2-seam", Case::Uv2Seam, 150}, {"uv3-seam", Case::Uv3Seam, 150},
        {"material-before", Case::MaterialBefore, 200},
        {"material-after-1", Case::MaterialAfter1, 150},
        {"material-after-2", Case::MaterialAfter2, 150},
        {"material-after-3", Case::MaterialAfter3, 150},
        {"bad-layout", Case::BadLayout, 200}, {"depth-write", Case::DepthWrite, 200},
        {"blend-disabled", Case::BlendDisabled, 200}, {"wet", Case::Wet, 200},
        {"wrong-additive", Case::WrongAdditive, 200}, {"bloom-seam", Case::BloomSeam, 150},
        {"bloom-depth", Case::BloomNoDepth, 200}, {"bloom-blend", Case::BloomWrongBlend, 200},
    };
    for (const NegativeCase& test : cases) {
        Result negative;
        const uint32_t expected = mode == 1 ? test.joined : 200;
        if (!RunCase(test.name, 0, test.kind, expected, &negative)) return 1;
    }
    if (mode == 2 && (!g_verifyChecks || g_verifyMismatches)) {
        std::fprintf(stderr, "FAIL: verify mode checks=%u mismatches=%u\n", g_verifyChecks, g_verifyMismatches);
        return 1;
    }
    const char* cap = std::getenv("GXV_OCEAN_ROWS");
    const unsigned limit = cap ? std::clamp(std::atoi(cap), 2, 24) : 4;
    const auto verts = [=](unsigned n) { return mode == 1 ? 25 * (n + (n + limit - 1) / limit) : 50 * n; };
    Result bowl, seam, last;
    if (!RunCase("bowl", 0, Case::Bowl, verts(24), &bowl) ||
        !RunCase("late-seam", 0, Case::LateSeam, verts(19) + verts(5), &seam) ||
        !RunCase("last-partial", 2, Case::Bowl, verts(23) + 50, &last) ||
        bowl.geometry != last.geometry || bowl.uniforms != last.uniforms || bowl.geometry == seam.geometry ||
        g_verifyMismatches) return 1;
    Result underwater, bloom, bloomTail;
    if (!RunCase("underwater", 0, Case::Submerged, verts(24), &underwater) ||
        !RunCase("bloom", 0, Case::Bloom, verts(24), &bloom) ||
        !RunCase("bloom-tail", 2, Case::Bloom, verts(23) + 50, &bloomTail) ||
        bloom.geometry != bloomTail.geometry || bloom.uniforms != bloomTail.uniforms || g_verifyMismatches) return 1;
    // GXV_OCEAN_MESH: the grid packet against the strips above, whole and cut, each pass; a packet cut by the end of a feed.
    {
        const char* fe = std::getenv("GXV_OCEAN_MESH_FE");
        const char* soft = std::getenv("GXV_SOFTXFORM");
        const char* par = std::getenv("GXV_FE_PARALLEL");
        const bool direct = !(fe && std::atoi(fe) != 1) && soft && std::atoi(soft) < 50 && !(par && std::atoi(par) != 0);
        const Result* whole[3] = {&bowl, &underwater, &bloom};
        const Case kinds[3] = {Case::Bowl, Case::Submerged, Case::Bloom};
        const char* names[3] = {"bowl", "underwater", "bloom"};
        const Cut cuts[] = {{0, 24, 0, 24}, {3, 17, 2, 21}, {0, 9, 7, 24}, {11, 24, 0, 18}, {22, 24, 4, 23}, {5, 6, 0, 24}};
        for (unsigned k = 0; k < 3; ++k) {
            for (unsigned c = 0; c < sizeof cuts / sizeof cuts[0]; ++c) {
                g_cut = cuts[c];
                const unsigned cols = g_cut.c1 - g_cut.c0 + 1, side = g_cut.y1 - g_cut.y0 + 1;
                const unsigned stripVerts = (cols - 1) * 2 * side;
                char name[64];
                Result strips, grid, tail;
                g_form = 2;
                std::snprintf(name, sizeof name, "cut%u-strips-%s", c, names[k]);
                const bool joined = mode == 1 && side == 25;
                if (!RunCase(name, 0, kinds[k], joined ? verts(cols - 1) : stripVerts, &strips)) return 1;
                g_form = 1;
                std::snprintf(name, sizeof name, "cut%u-mesh-%s", c, names[k]);
                if (!RunCase(name, 0, kinds[k], direct ? cols * side : stripVerts, &grid)) return 1;
                std::snprintf(name, sizeof name, "cut%u-mesh-tail-%s", c, names[k]);
                if (!RunCase(name, 2, kinds[k], direct ? cols * side : stripVerts, &tail)) return 1;
                g_form = 0;
                const Result* ref = c == 0 ? whole[k] : &strips;
                if (grid.geometry != ref->geometry || grid.uniforms != ref->uniforms || grid.triangles != ref->triangles ||
                    tail.geometry != ref->geometry || tail.uniforms != ref->uniforms || strips.geometry != ref->geometry ||
                    (direct && grid.draws != 1)) {
                    std::fprintf(stderr, "FAIL: ocean mesh %s cut %u differs from its strips\n", names[k], c);
                    return 1;
                }
            }
        }
        if (g_meshDiffering || g_meshDifferLines || (fe && std::atoi(fe) == 2 && !g_meshVerified)) {
            std::fprintf(stderr, "FAIL: GXV_OCEAN_MESH_FE=2 verified %u, differing %u\n", g_meshVerified, g_meshDiffering);
            return 1;
        }
        g_cut = {0, 24, 0, 24};
        std::printf("ocean-mesh: 18 grids (3 passes x 6 cuts) equal to their strips, %s\n", direct ? "drawn as one grid" : "drawn as strips");
    }
    const unsigned repeats = std::getenv("OCEAN_SMOKE") || mode == 2 ? 20 : 2400;
    for (int form : {0, 1})
    for (Case which : {Case::Bowl, Case::Submerged, Case::Bloom}) {
        size_t ignoredSetup = 0;
        MakeUvArrays();
        g_form = form;
        const auto timed = Stream(which, &ignoredSetup);
        g_form = 0;
        const auto start = std::chrono::steady_clock::now();
        for (unsigned i = 0; i < repeats; ++i) {
            vgx::ResetState();
            vgx::Pending().clear();
            vgx::g.efbW = 640; vgx::g.efbH = 456;
            if (!Drain(timed, 0)) return 1;
            vgx::FrontPresent(true, nullptr);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::printf("timing mode=%ld repeats=%u wall_ms=%.3f us_per_stream=%.3f pass=%s%s bytes=%zu\n",
                    mode, repeats, ms, ms * 1000.0 / repeats, form ? "mesh-" : "",
                    which == Case::Bloom ? "bloom" : which == Case::Submerged ? "underwater" : "surface", timed.size());
    }
    return 0;
}
