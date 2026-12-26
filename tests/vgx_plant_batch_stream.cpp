// bash tools/test_vgx_plant_batch_stream.sh
// GXV_WATERPLANT_BATCH (decomp WaterPlant.cpp), the front end's side: a bed of sea grass as 8-vertex strips against the same bed as GX_QUADS batches
// (port/plant_batch.h): the same triangles of the same material (shaders, layout, uniform blocks), and what each costs the front end.
#include "port/plant_batch.h"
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
#include <array>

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

const float g_uv[16] = {0, 0, 1, 0, 0, 0.2f, 1, 0.2f, 0, 0.5f, 1, 0.5f, 0, 1, 1, 1};
uint8_t g_uvBytes[64]; // (as the guest holds them)

// WaterPlantDrawInit::initDraw's state: position direct, an 8-bit index into the texture coordinates, one TEV stage, alpha test > 50, blended, Z written.
void Setup(std::vector<uint8_t>& b) {
    CP(b, 0x50, 1u << 9);
    CP(b, 0x60, 2u);
    CP(b, 0x70, 1u | (4u << 1) | (1u << 21) | (4u << 22));
    CP(b, 0xA4, 0x1000);
    CP(b, 0xB4, 8);
    BP(b, 0x00, 0x01 | (1u << 4));
    BP(b, 0x28, 0x40 | (7u << 7));
    BP(b, 0xC0, (8u << 12) | (15u << 8) | (15u << 4) | 15u | (1u << 19));
    BP(b, 0xC1, (4u << 13) | (7u << 10) | (7u << 7) | (7u << 4) | (1u << 19));
    BP(b, 0xF3, 50u | (50u << 8) | (4u << 16) | (4u << 19) | (1u << 22));
    BP(b, 0x40, 1u | (3u << 1) | (1u << 4));
    BP(b, 0x41, 0x4a1 | (1u << 3));
    const auto xfWord = [&b](uint16_t addr, uint32_t v) { b.push_back(0x10); Half(b, 0); Half(b, addr); Word(b, v); };
    xfWord(0x1040, 5u << 7);
    xfWord(0x1009, 1);
    xfWord(0x103F, 1);
    xfWord(0x1018, 60u << 6);
    const float proj[7] = {1.3f, 0.0f, 1.7f, 0.0f, -1.0f, -10.0f, 0.0f};
    XF(b, 0x1020, proj, 7);
    const float m[12] = {0.8f, 0, -0.6f, 0, 0, 1, 0, -200, 0.6f, 0, 0.8f, -2500};
    XF(b, 0x0000, m, 12);
}
using Cells = std::vector<port::plantbatch::Rungs>;
Cells Bed(unsigned n) {
    Cells v(n);
    for (auto& r : v) {
        const float x = 1000 * (Rand() - 0.5f), z = 1000 * (Rand() - 0.5f), h = 150 + 300 * Rand();
        const float up[4] = {h, 0.8f * h, 0.5f * h, 0};
        for (int k = 0; k < 4; ++k) { r.c[k][0] = x + (k < 3 ? 20 * (Rand() - 0.5f) : 0); r.c[k][1] = up[k]; r.c[k][2] = z; }
        r.dx = 16; r.dz = 12;
    }
    return v;
}
std::vector<uint8_t> Stream(const Cells& bed, unsigned batch, unsigned* primitives) {
    namespace pb = port::plantbatch;
    std::vector<uint8_t> b;
    Setup(b);
    if (batch <= 1) {
        for (const auto& r : bed) {
            b.push_back(0x98); Half(b, 8); ++*primitives;
            for (unsigned v = 0; v < 8; ++v) { float p[3]; pb::Corner(r, v, p); F32(b, p[0]); F32(b, p[1]); F32(b, p[2]); b.push_back(static_cast<uint8_t>(v)); }
        }
        return b;
    }
    for (size_t at = 0; at < bed.size(); at += batch) {
        const size_t k = std::min<size_t>(batch, bed.size() - at);
        b.push_back(0x80); Half(b, static_cast<uint16_t>(k * pb::kVerts)); ++*primitives;
        for (size_t i = at; i < at + k; ++i) { uint8_t t[pb::kBytes]; pb::Write(t, bed[i]); b.insert(b.end(), t, t + sizeof t); }
    }
    return b;
}

struct Result {
    std::vector<uint64_t> tris;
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
        uint64_t corner[3];
        for (uint32_t j = 0; j < d.idxCount; ++j) {
            const uint32_t idx = b.idx[d.idxOffset + j];
            const size_t base = b.vtxChunks.empty() ? 0 : b.vtxChunks[d.vchunk];
            const size_t at = base + d.vtxOffset + static_cast<size_t>(idx) * layout.stride;
            if (at + layout.stride > b.vtx.size()) return;
            corner[j % 3] = Hash(b.vtx.data() + at, layout.stride, state);
            if (j % 3 == 2) { std::sort(corner, corner + 3); r.tris.push_back(Hash(corner, sizeof corner, 1469598103934665603ull)); }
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

int main(int argc, char** argv) {
    for (int i = 0; i < 16; ++i) { uint32_t u; std::memcpy(&u, &g_uv[i], 4); for (int k = 0; k < 4; ++k) g_uvBytes[4 * i + k] = static_cast<uint8_t>(u >> (24 - 8 * k)); }
    vgx::GuestHooks hooks{};
    hooks.resolve = [](uint32_t a, uint32_t* avail) -> const uint8_t* { if (a < 0x1000 || a >= 0x1040) { *avail = 0; return nullptr; } *avail = 0x1040 - a; return g_uvBytes + (a - 0x1000); };
    vgx::SetGuestHooks(hooks);
    vgx::split::FrameBegin();
    const char* soft = std::getenv("GXV_SOFTXFORM");
    const unsigned limit = soft ? static_cast<unsigned>(std::atoi(soft)) : 128u;
    if (argc > 1) { // (callgrind: 200 pictures of 91 plants, one way)
        const Cells bed = Bed(91);
        unsigned n = 0;
        const auto s = Stream(bed, std::atoi(argv[1]), &n);
        Result r;
        for (int i = 0; i < 200; ++i) if (!Run(s, &r)) return 1;
        return 0;
    }
    double us[2] = {0, 0};
    uint32_t draws[2] = {0, 0}, prims[2] = {0, 0};
    for (unsigned run = 0; run < 40; ++run) {
        const Cells bed = Bed(1 + run * 4);
        unsigned n[2] = {0, 0};
        const std::vector<uint8_t> st[2] = {Stream(bed, 1, &n[0]), Stream(bed, port::plantbatch::kMaxPlants, &n[1])};
        Result r[2];
        for (int w = 0; w < 2; ++w) {
            double best = 1e30;
            for (int rep = 0; rep < 15; ++rep) {
                const auto t0 = std::chrono::steady_clock::now();
                if (!Run(st[w], &r[w])) { std::fprintf(stderr, "FAIL: no records\n"); return 1; }
                best = std::min(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
            }
            us[w] += best; draws[w] += r[w].draws; prims[w] += n[w];
        }
        bool same = r[0].tris.size() == 6 * bed.size() && r[1].tris.size() == r[0].tris.size();
        // (limit 0: both ways through the vertex shader, so the bytes are comparable; pieces of two triangles in order)
        if (same && limit == 0)
            for (size_t t = 0; t < r[0].tris.size(); t += 2)
                same = same && std::minmax(r[0].tris[t], r[0].tris[t + 1]) == std::minmax(r[1].tris[t], r[1].tris[t + 1]);
        if (!same) { std::fprintf(stderr, "FAIL: run %u: triangles differ (%zu, %zu)\n", run, r[0].tris.size(), r[1].tris.size()); return 1; }
    }
    std::printf("sea grass: limit %u: %u strips against %u batches, %u / %u records; triangles %s; host front end %.1f / %.1f us a picture\n", limit, prims[0], prims[1],
                draws[0], draws[1], limit == 0 ? "and material equal" : "as many", us[0] / 40, us[1] / 40);
    return 0;
}
