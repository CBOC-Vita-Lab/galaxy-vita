// bash tools/test_vgx_marine_batch_stream.sh
// GXV_MARINE_BATCH (decomp MarineSnow.cpp), the front end's side: the quads of a marine-snow cell sent as single GX_QUADS
// primitives (the original path) against the same quads in primitives of up to limit / 4 quads. With the same matrix and TEV
// register in front of them, the records the front end makes must hold the same vertex bytes (after its CPU transform and
// register fold), the same uniform blocks and the same triangles in the same order.
#include "vgx_cmd.h"
#include "vgx_state.h"
#include "vgx_fesplit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define port_log_summary port_log_summary_drawmemo_stub
#include "vgx_drawmemo_link_stubs.cpp"
#undef port_log_summary

namespace {
uint64_t Hash(const void* p, size_t n, uint64_t h) {
    const auto* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
void Word(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v >> 24)); b.push_back(static_cast<uint8_t>(v >> 16));
    b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v));
}
void Half(std::vector<uint8_t>& b, uint16_t v) { b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v)); }
void F32(std::vector<uint8_t>& b, float f) { uint32_t u; std::memcpy(&u, &f, sizeof u); Word(b, u); }
void CP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) { b.push_back(0x08); b.push_back(r); Word(b, v); }
void BP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) { b.push_back(0x61); Word(b, (static_cast<uint32_t>(r) << 24) | (v & 0xFFFFFFu)); }
void XF(std::vector<uint8_t>& b, uint16_t addr, const float* f, unsigned n) {
    b.push_back(0x10); Half(b, static_cast<uint16_t>(n - 1)); Half(b, addr);
    for (unsigned i = 0; i < n; ++i) F32(b, f[i]);
}

uint32_t g_seed = 99;
float Rand() { g_seed = g_seed * 1664525u + 1013904223u; return static_cast<float>(g_seed >> 8) / 16777216.0f; }

// MarineSnow's state: position and one texture coordinate direct, one TEV stage (colour TEXC, alpha A0 * TEXA), blended, no Z write.
// chans 1: as the game sets it (TDDraw::setup); 0: the variant whose TEV register folds into the vertices (the particle path).
unsigned g_chans = 1;
void Setup(std::vector<uint8_t>& b) {
    CP(b, 0x50, 1u << 9);
    CP(b, 0x60, 1u);
    CP(b, 0x70, 1u | (4u << 1) | (1u << 21) | (4u << 22));
    BP(b, 0x00, 0x01 | (g_chans << 4));                                  // one texgen, one stage
    BP(b, 0x28, 0x40 | (7u << 7));                                       // stage 0: map 0, coordinate 0, no colour channel
    BP(b, 0xC0, (15u << 12) | (12u << 8) | (8u << 4) | 15u | (1u << 19)); // ZERO, ONE, TEXC, ZERO
    BP(b, 0xC1, (7u << 13) | (1u << 10) | (4u << 7) | (7u << 4) | (1u << 19)); // ZERO, A0, TEXA, ZERO
    BP(b, 0xF3, (7u << 16) | (7u << 19));                                // alpha test: always
    BP(b, 0x40, 7);
    BP(b, 0x41, 0x4a1 | (1u << 3));
    // One texgen from TEX0 through the identity matrix (XF 0x1040: source row 5), the channel count, the texgen count.
    const auto xfWord = [&b](uint16_t addr, uint32_t v) { b.push_back(0x10); Half(b, 0); Half(b, addr); Word(b, v); };
    xfWord(0x1040, 5u << 7);
    xfWord(0x1009, g_chans);
    xfWord(0x103F, 1);
    xfWord(0x1018, 60u << 6); // (texture matrix 0: the identity slot)
    // A perspective projection (XF 0x1020..0x1026).
    const float proj[7] = {1.3f, 0.0f, 1.7f, 0.0f, -1.0f, -10.0f, 0.0f};
    XF(b, 0x1020, proj, 7);
}

struct Cell {
    float m[12];
    uint32_t alpha;
    unsigned quads;
    float pos[16][3];
};

std::vector<Cell> Cells(unsigned n) {
    std::vector<Cell> cells(n);
    const float angle = 0.7f, c = std::cos(angle), s = std::sin(angle);
    for (Cell& cell : cells) {
        // The camera's rotation (the same for every cell) and the cell's translation; every quad in front of the eye.
        const float m[12] = {c, 0, -s, 300.0f * (Rand() - 0.5f), 0, 1, 0, 200.0f * (Rand() - 0.5f), s, 0, c, -1500.0f - 1000.0f * Rand()};
        std::memcpy(cell.m, m, sizeof m);
        cell.alpha = 1 + static_cast<uint32_t>(Rand() * 240.0f);
        cell.quads = 1 + static_cast<unsigned>(Rand() * 15.99f);
        for (auto& p : cell.pos) { p[0] = 200.0f * (Rand() - 0.5f); p[1] = 200.0f * (Rand() - 0.5f); p[2] = 200.0f * (Rand() - 0.5f); }
    }
    return cells;
}

// batch: the most quads a primitive holds (1: the original path).
std::vector<uint8_t> Stream(const std::vector<Cell>& cells, unsigned batch, unsigned* primitives) {
    std::vector<uint8_t> b;
    Setup(b);
    static const float corner[4][2] = {{-10, -10}, {10, -10}, {10, 10}, {-10, 10}};
    static const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (const Cell& cell : cells) {
        BP(b, 0xE2, cell.alpha << 12); // GX_TEVREG0: red 0, alpha
        BP(b, 0xE3, 0);                //             blue 0, green 0
        XF(b, 0x0000, cell.m, 12);
        for (unsigned at = 0; at < cell.quads; at += batch) {
            const unsigned k = cell.quads - at < batch ? cell.quads - at : batch;
            b.push_back(0x80);
            Half(b, static_cast<uint16_t>(4 * k));
            ++*primitives;
            for (unsigned q = at; q < at + k; ++q) {
                for (unsigned v = 0; v < 4; ++v) {
                    F32(b, cell.pos[q][0] + corner[v][0]); F32(b, cell.pos[q][1] + corner[v][1]); F32(b, cell.pos[q][2]);
                    F32(b, uv[v][0]); F32(b, uv[v][1]);
                }
            }
        }
    }
    return b;
}

struct Result {
    uint64_t hash = 1469598103934665603ull;
    uint32_t draws = 0, vertices = 0, triangles = 0, folded = 0, matrices = 0;
    bool ok = false;
};
Result g_result;

// Every triangle corner in the order drawn: its vertex bytes, with its record's shaders, layout and uniform blocks.
void Observe() {
    Result r;
    vgx::CmdBuf& b = vgx::Pending();
    r.draws = static_cast<uint32_t>(b.draws.size());
    std::vector<uint32_t> mv;
    for (const vgx::DrawRec& d : b.draws) {
        if (std::find(mv.begin(), mv.end(), d.ublock[vgx::UB_MV]) == mv.end()) mv.push_back(d.ublock[vgx::UB_MV]);
        const vgx::VtxLayout layout = vgx::MakeLayout(d.layoutMask);
        r.vertices += d.vtxCount;
        r.triangles += d.idxCount / 3;
        if ((d.layoutMask & (vgx::VL_COL0 | vgx::VL_COL1)) == (vgx::VL_COL0 | vgx::VL_COL1)) ++r.folded;
        uint64_t state = 1469598103934665603ull;
        state = Hash(&d.vsId, sizeof d.vsId, state);
        state = Hash(&d.fsId, sizeof d.fsId, state);
        state = Hash(&d.layoutMask, sizeof d.layoutMask, state);
        for (unsigned block = 0; block < vgx::UB_COUNT; ++block) {
            const uint32_t off = d.ublock[block];
            if (off == vgx::kNoBlock) continue;
            if (off >= b.uni.size()) return;
            size_t end = b.uni.size();
            for (unsigned other = 0; other < vgx::UB_COUNT; ++other) {
                const uint32_t next = d.ublock[other];
                if (next != vgx::kNoBlock && next > off && next < end) end = next;
            }
            const size_t bytes = std::min<size_t>(vgx::kUbSize[block] * sizeof(float), (end - off) * sizeof(float));
            state = Hash(&block, sizeof block, state);
            state = Hash(b.uni.data() + off, bytes, state);
        }
        for (uint32_t j = 0; j < d.idxCount; ++j) {
            const uint32_t idx = b.idx[d.idxOffset + j];
            const size_t base = b.vtxChunks.empty() ? 0 : b.vtxChunks[d.vchunk];
            const size_t at = base + d.vtxOffset + static_cast<size_t>(idx) * layout.stride;
            if (at + layout.stride > b.vtx.size()) return;
            r.hash = Hash(b.vtx.data() + at, layout.stride, r.hash);
            r.hash = Hash(&state, sizeof state, r.hash);
        }
    }
    r.matrices = static_cast<uint32_t>(mv.size()); // (1: every record shares the model-view block, the vertices were transformed on the CPU)
    r.ok = true;
    g_result = r;
}

bool Run(const std::vector<uint8_t>& stream, Result* out) {
    vgx::ResetState();
    vgx::Pending().clear();
    vgx::g.efbW = 640;
    vgx::g.efbH = 456;
    size_t read = 0;
    while (read < stream.size()) {
        const uint32_t used = vgx::ProcessStream(stream.data() + read, static_cast<uint32_t>(stream.size() - read), false);
        if (!used) return false;
        read += used;
    }
    g_result = Result{};
    vgx::FrontPresent(true, [] { Observe(); });
    *out = g_result;
    vgx::ResetState();
    return out->ok;
}
} // namespace

extern "C" void port_log_summary(const char*, ...) {}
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
    vgx::GuestHooks hooks{};
    hooks.resolve = [](uint32_t, uint32_t* avail) -> const uint8_t* { *avail = 0; return nullptr; };
    vgx::SetGuestHooks(hooks);
    vgx::split::FrameBegin();
    const char* soft = std::getenv("GXV_SOFTXFORM");
    const unsigned limit = soft ? static_cast<unsigned>(std::atoi(soft)) : 128u;
    // (MarineSnow.cpp marineBatchQuads)
    const unsigned batch = limit < 8 ? 1u : limit >= 64 ? 16u : limit / 4;
    unsigned quads = 0, single = 0, batched = 0, softRuns = 0, foldRuns = 0, records = 0;
    double usSingle = 0, usBatched = 0;
    for (unsigned run = 0; run < 60; ++run) {
        g_chans = run % 3 == 2 ? 0 : 1;
        const std::vector<Cell> cells = Cells(1 + run * 3);
        unsigned n1 = 0, nb = 0;
        const std::vector<uint8_t> a = Stream(cells, 1, &n1), b = Stream(cells, batch, &nb);
        Result ra, rb;
        double bestA = 1e30, bestB = 1e30;
        for (int rep = 0; rep < 15; ++rep) {
            const auto t0 = std::chrono::steady_clock::now();
            if (!Run(a, &ra)) { std::fprintf(stderr, "FAIL: the single quads made no records\n"); return 1; }
            const auto t1 = std::chrono::steady_clock::now();
            if (!Run(b, &rb)) { std::fprintf(stderr, "FAIL: the batches made no records\n"); return 1; }
            const auto t2 = std::chrono::steady_clock::now();
            bestA = std::min(bestA, std::chrono::duration<double, std::micro>(t1 - t0).count());
            bestB = std::min(bestB, std::chrono::duration<double, std::micro>(t2 - t1).count());
        }
        usSingle += bestA;
        usBatched += bestB;
        if (ra.hash != rb.hash || ra.triangles != rb.triangles || ra.vertices != rb.vertices || ra.triangles != 2 * n1 || ra.draws != rb.draws ||
            ra.folded != rb.folded || ra.matrices != rb.matrices) {
            std::fprintf(stderr, "FAIL: run %u: single %016llx (%u records, %u vertices, %u triangles, %u folded) batched %016llx (%u, %u, %u, %u)\n", run,
                         static_cast<unsigned long long>(ra.hash), ra.draws, ra.vertices, ra.triangles, ra.folded,
                         static_cast<unsigned long long>(rb.hash), rb.draws, rb.vertices, rb.triangles, rb.folded);
            return 1;
        }
        if (std::getenv("MARINE_BATCH_TRACE"))
            std::fprintf(stderr, "run %u: %zu cells, %u quads, %u primitives batched: %u records (%u folded, %u matrices), %u vertices\n", run,
                         cells.size(), n1, nb, ra.draws, ra.folded, ra.matrices, ra.vertices);
        quads += n1;
        single += n1;
        batched += nb;
        records += ra.draws;
        softRuns += ra.matrices == 1;
        foldRuns += ra.folded == ra.draws;
    }
    std::printf("marine batch: limit %u (up to %u quads a primitive): 60 streams, %u quads in %u primitives against %u; %u records, their vertex bytes, "
                "uniforms and triangles equal; %u streams transformed on the CPU, %u with the register folded into the vertices; host front end (best of 15) "
                "%.1f us against %.1f us a stream\n",
                limit, batch, quads, batched, single, records, softRuns, foldRuns, usBatched / 60, usSingle / 60);
    if (batch > 1 && batched * 2 > single) { std::fprintf(stderr, "FAIL: nothing batched\n"); return 1; }
    // (the path the game's quads take must be the one compared: CPU transform wherever the limit allows the single quad)
    if (limit >= 4 && (softRuns != 60 || foldRuns != 20)) { std::fprintf(stderr, "FAIL: the CPU-transform or fold path was not taken\n"); return 1; }
    return 0;
}
