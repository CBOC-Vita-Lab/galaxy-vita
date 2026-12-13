// tools/test_vgx_marine_snow_gl.sh
// GXV_MARINE_BATCH and GXV_MARINE_FOLD (decomp MarineSnow.cpp), as pictures: the marine snow's GX stream through the production
// front end and the GLES back end on Mesa (no game data). The same cells of quads over a background, blended (TEXC, A0 * TEXA), as
//   - single quads with one colour channel (the original stream),
//   - the cell's quads in primitives of up to limit / 4 quads (GXV_MARINE_BATCH),
//   - each of the two with no colour channel (GXV_MARINE_FOLD: the front end then carries the cell's TEV register in the vertices
//     and draws the cells as one record).
// Every picture must equal the first, pixel for pixel.
#include "vgx_state.h"
#include <GLES2/gl2.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}
namespace {
using namespace vgx;
alignas(32) unsigned char readDestination[32];
alignas(32) uint8_t g_texels[32 * 32 * 4];
unsigned failures = 0;
void Check(bool ok, const char* name) {
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
void BP(unsigned reg, unsigned value) { WriteBP(reg << 24 | value); }
void XF(unsigned reg, unsigned value) { WriteXF(reg, 1, &value); }

void Word(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v >> 24)); b.push_back(static_cast<uint8_t>(v >> 16));
    b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v));
}
void Half(std::vector<uint8_t>& b, uint16_t v) { b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v)); }
void F32(std::vector<uint8_t>& b, float f) { Word(b, f2u(f)); }
void SBP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) { b.push_back(0x61); Word(b, (static_cast<uint32_t>(r) << 24) | (v & 0xFFFFFFu)); }
void SXF(std::vector<uint8_t>& b, uint16_t addr, const float* f, unsigned n) {
    b.push_back(0x10); Half(b, static_cast<uint16_t>(n - 1)); Half(b, addr);
    for (unsigned i = 0; i < n; ++i) F32(b, f[i]);
}
void SXFw(std::vector<uint8_t>& b, uint16_t addr, uint32_t v) { b.push_back(0x10); Half(b, 0); Half(b, addr); Word(b, v); }
void SCP(std::vector<uint8_t>& b, uint8_t r, uint32_t v) { b.push_back(0x08); b.push_back(r); Word(b, v); }

uint32_t g_seed = 4711;
float Rand() { g_seed = g_seed * 1664525u + 1013904223u; return static_cast<float>(g_seed >> 8) / 16777216.0f; }

struct Cell {
    float m[12];
    uint32_t alpha;
    unsigned quads;
    float pos[16][3];
};
std::vector<Cell> Cells(unsigned n, float yaw) {
    std::vector<Cell> cells(n);
    const float c = std::cos(yaw), s = std::sin(yaw);
    for (Cell& cell : cells) {
        // (the camera's rotation and the cell's translation, in front of the eye; some cells partly outside the picture)
        const float m[12] = {c, 0, -s, 1400.0f * (Rand() - 0.5f), 0, 1, 0, 1000.0f * (Rand() - 0.5f), s, 0, c, -900.0f - 1200.0f * Rand()};
        std::memcpy(cell.m, m, sizeof m);
        cell.alpha = 1 + static_cast<uint32_t>(Rand() * 240.0f);
        cell.quads = 1 + static_cast<unsigned>(Rand() * 15.99f);
        for (auto& p : cell.pos) { p[0] = 500.0f * (Rand() - 0.5f); p[1] = 500.0f * (Rand() - 0.5f); p[2] = 500.0f * (Rand() - 0.5f); }
    }
    return cells;
}

// The snow's material and quads as GX commands. chans: 1 as TDDraw::setup leaves it, 0 with GXV_MARINE_FOLD; batch: quads a primitive.
std::vector<uint8_t> Snow(const std::vector<Cell>& cells, unsigned chans, unsigned batch, unsigned* primitives) {
    std::vector<uint8_t> b;
    SCP(b, 0x50, 1u << 9);
    SCP(b, 0x60, 1u);
    SCP(b, 0x70, 1u | (4u << 1) | (1u << 21) | (4u << 22));
    SBP(b, 0x00, 0x01 | (chans << 4));
    SXFw(b, 0x1009, chans);
    SXFw(b, 0x103F, 1);
    SXFw(b, 0x1040, 5u << 7);
    SXFw(b, 0x1018, 60u << 6);
    SBP(b, 0x28, 0x40 | (7u << 7));
    SBP(b, 0xC0, (15u << 12) | (12u << 8) | (8u << 4) | 15u | (1u << 19));      // ZERO, ONE, TEXC, ZERO
    SBP(b, 0xC1, (7u << 13) | (1u << 10) | (4u << 7) | (7u << 4) | (1u << 19)); // ZERO, A0, TEXA, ZERO
    SBP(b, 0xF3, (7u << 16) | (7u << 19));
    SBP(b, 0x40, 7);                    // Z test, no Z write
    SBP(b, 0x41, 0x4a1 | (1u << 3));    // source alpha, inverse source alpha
    SBP(b, 0x42, 0);
    static const float corner[4][2] = {{-60, -60}, {60, -60}, {60, 60}, {-60, 60}};
    static const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (const Cell& cell : cells) {
        SBP(b, 0xE2, cell.alpha << 12);
        SBP(b, 0xE3, 0);
        SXF(b, 0x0000, cell.m, 12);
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
    if (!chans) { // (the game puts the channel count back after the snow)
        SBP(b, 0x00, 0x11);
        SXFw(b, 0x1009, 1);
    }
    return b;
}

void Background(unsigned k) { // opaque bands in front of the far plane, no texture: colour C0
    const uint32_t ident[] = {f2u(1), 0, 0, 0, 0, f2u(1), 0, 0, 0, 0, f2u(1), 0};
    WriteXF(0, 12, ident);
    BP(0x00, 0);
    XF(0x1009, 0);
    XF(0x103F, 0);
    BP(0x28, 7u << 7);
    BP(0xC0, (2u << 12) | (15u << 8) | (15u << 4) | 15u | (1u << 19));
    BP(0xC1, (1u << 13) | (7u << 10) | (7u << 7) | (7u << 4) | (1u << 19));
    BP(0xF3, (7u << 16) | (7u << 19));
    BP(0x40, 1 | (7u << 1) | (1u << 4));
    BP(0x41, (1u << 3) | (1u << 4));
    BP(0x42, 1u << 8);
    for (unsigned i = 0; i < 4; ++i) {
        BP(0xE2, ((40 + 60 * i + 30 * k) & 255) | 255u << 12);
        BP(0xE3, ((90 + 50 * i + 70 * k) & 255) | ((200 - 40 * i + 17 * k) & 255) << 12);
        const float z = -5000, x = 6000, top = 4000.0f - 2000.0f * static_cast<float>(i), bottom = top - 2000.0f;
        const float v[] = {-x, bottom, z, 0, x, bottom, z, 0, x, top, z, 0, -x, top, z, 0};
        DrawDecoded(0x80, 0, reinterpret_cast<const uint8_t*>(v), 4);
    }
}

std::vector<uint8_t> Picture(const std::vector<Cell>& cells, unsigned k, unsigned chans, unsigned batch, unsigned* primitives, unsigned* draws) {
    Background(k);
    auto& t = g.tex[0];
    t = TexSlot{};
    t.valid = true;
    t.obj.data = g_texels;
    t.obj.width = t.obj.height = 32;
    t.obj.format = 6; // RGBA8
    t.obj.minFilter = t.obj.magFilter = 1;
    g.bpTexStale = 0;
    g.texDirty = true;
    g.texSlotDirty = 1;
    const std::vector<uint8_t> stream = Snow(cells, chans, batch, primitives);
    size_t read = 0;
    while (read < stream.size()) {
        const uint32_t used = ProcessStream(stream.data() + read, static_cast<uint32_t>(stream.size() - read), false);
        if (!used) { Check(false, "the stream is consumed"); return {}; }
        read += used;
    }
    g.texCopySrc = EfbRect{0, 0, 64, 64};
    g.texCopyDstW = g.texCopyDstH = 64;
    g.texCopyFmt = 6;
    QueueCopyTex(readDestination, false);
    const auto id = Pending().copyTex.back().texId;
    *draws += static_cast<unsigned>(Pending().draws.size());
    FrontPresent(false, nullptr);
    std::vector<uint8_t> pixels;
    int w = 0, h = 0;
    if (!backend::DebugReadTexture(id, pixels, w, h) || w <= 0 || h <= 0) { Check(false, "picture read back"); return {}; }
    return pixels;
}
}

int main() {
    Check(host::CreateContext(), "GLES context");
    Check(backend::Init(384, 384), "production backend init (render 384x384 for a 64x64 EFB)");
    if (failures) return 1;
    ResetState();
    g.efbW = g.efbH = 64;
    QueueSetTarget();
    BP(0x43, 1);
    BP(0x20, 342u | (342u << 12));
    BP(0x21, 405u | (405u << 12));
    BP(0x59, 171u | (171u << 10));
    for (unsigned t = 0; t < 4; ++t) { BP(0xF6 + 2 * t, 0u | (1u << 2)); BP(0xF7 + 2 * t, 2u | (3u << 2)); } // (identity swap tables)
    const uint32_t ident[] = {f2u(1), 0, 0, 0, 0, f2u(1), 0, 0, 0, 0, f2u(1), 0};
    WriteXF(60 * 4, 12, ident);
    // A perspective projection: near 10, far 10000.
    const uint32_t proj[] = {f2u(1.3f), 0, f2u(1.3f), 0, f2u(-10.0f / 9990.0f), f2u(-100000.0f / 9990.0f), 0};
    WriteXF(0x1020, 7, proj);
    const uint32_t vp[] = {f2u(32), f2u(-32), f2u(16777215.0f), f2u(374), f2u(374), f2u(16777215.0f)};
    WriteXF(0x101A, 6, vp);
    for (unsigned i = 0; i < sizeof g_texels; ++i) g_texels[i] = static_cast<uint8_t>(Rand() * 255.99f);

    const char* soft = std::getenv("GXV_SOFTXFORM");
    const unsigned limit = soft ? static_cast<unsigned>(std::atoi(soft)) : 128u;
    const unsigned batch = limit < 8 ? 1u : limit >= 64 ? 16u : limit / 4;
    unsigned prims[4] = {}, draws[4] = {}, same[4] = {}, coloured = 0, controls[2] = {};
    size_t worst[4] = {};
    constexpr unsigned kPictures = 24;
    for (unsigned k = 0; k < kPictures; ++k) {
        const std::vector<Cell> cells = Cells(4 + 3 * k, 0.1f * static_cast<float>(k));
        std::vector<uint8_t> pic[4];
        for (unsigned v = 0; v < 4; ++v) {
            pic[v] = Picture(cells, k, v < 2 ? 1 : 0, (v & 1) ? batch : 1, &prims[v], &draws[v]);
            if (pic[v].empty()) return 1;
        }
        // (the snow is in the picture: it differs from the bands alone somewhere)
        unsigned snow = 0;
        for (size_t i = 0; i + 3 < pic[0].size(); i += 4 * 97) snow += pic[0][i] != pic[0][(i / (4 * 384)) * 4 * 384];
        coloured += snow != 0;
        for (unsigned v = 1; v < 4; ++v) {
            size_t differing = 0;
            for (size_t i = 0; i < pic[0].size(); ++i) differing += pic[0][i] != pic[v][i];
            same[v] += differing == 0 && pic[v].size() == pic[0].size();
            if (differing > worst[v]) worst[v] = differing;
        }
        // Controls: the comparison sees one register step of one cell, with and without the colour channel.
        std::vector<Cell> other = cells;
        other[cells.size() / 2].alpha ^= 1u;
        for (unsigned chans = 0; chans < 2; ++chans) {
            unsigned ignoredPrims = 0, ignoredDraws = 0;
            const std::vector<uint8_t> control = Picture(other, k, chans, batch, &ignoredPrims, &ignoredDraws);
            if (control.empty()) return 1;
            controls[chans] += control != pic[0];
        }
    }
    std::printf("info: %u pictures (%u with snow over the bands), limit %u; primitives: single %u, batched %u; records a picture: single %.1f, batched %.1f, "
                "no channel %.1f, no channel batched %.1f\n", kPictures, coloured, limit, prims[0], prims[1], draws[0] / double(kPictures),
                draws[1] / double(kPictures), draws[2] / double(kPictures), draws[3] / double(kPictures));
    std::printf("info: pictures equal to the single quads': batched %u, no channel %u, no channel batched %u of %u (most differing bytes %zu, %zu, %zu)\n",
                same[1], same[2], same[3], kPictures, worst[1], worst[2], worst[3]);
    std::printf("info: controls (one cell's register changed by 1): %u pictures changed without the channel, %u with it, of %u\n", controls[0], controls[1], kPictures);
    Check(coloured == kPictures, "the snow is drawn");
    Check(controls[0] >= kPictures / 2 && controls[1] >= kPictures / 2, "controls: a register step of 1 in one cell changes pixels");
    Check(same[1] == kPictures, "GXV_MARINE_BATCH: every picture equal to the single quads'");
    if (std::getenv("MARINE_FOLD_REPORT_ONLY") == nullptr) {
        Check(same[2] == kPictures && same[3] == kPictures, "GXV_MARINE_FOLD: every picture equal with no colour channel (the register in the vertices)");
        if (limit >= 4) Check(draws[2] < draws[0] && draws[3] == draws[2], "GXV_MARINE_FOLD: fewer records");
    }
    Check(glGetError() == GL_NO_ERROR, "no GL error");
    return failures ? 1 : 0;
}
