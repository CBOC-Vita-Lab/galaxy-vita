// GXV_EFBSWAP2_ADEAD (vgx_shadergen.cpp FsTexChannels): Mario's cold-water put-back (MarioActor::drawColdWaterDamage) through the production GX front end and
// GLES back end on Mesa (no game data; the game's own function: tests/vgx_coldwater_game.cpp). Every picture he swims in cold water the whole EFB is captured as RGB565 and drawn back in one-row strips, each shifted
// sideways, with TDDraw::setup(1, 0, 2): GX_REPLACE, no blend, alpha update off. The strip's TEV copies TEXA to an alpha nothing uses; counted as a reader of the
// alpha the RGB565 conversion sets, it kept the capture an ordinary copy (one GPU scene more a picture).
// Part 1: the channel rule against a forward taint walk over random keys. Part 2: the pictures. tools/test_vgx_coldwater_gl.sh runs it with the rule off and on.
#define XXH_INLINE_ALL
#include "vgx_shadergen.h"
#include "vgx_state.h"
#include <GLES2/gl2.h>
#include <xxhash.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}
namespace {
using namespace vgx;
unsigned failures = 0;
void Check(bool ok, const char* name) {
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
uint32_t Bits(uint32_t v, int at, int n) { return (v >> at) & ((1u << n) - 1u); }

// ---- part 1
// The alpha channels (texmap m, component j of the texel) that can reach the colour a key writes: every combiner taken as a function of all its selected inputs.
uint32_t ColourTaint(const FsKey& k) {
    uint32_t rc[4] = {}, ra[4] = {}, tex[4] = {};
    for (int s = 0; s < k.numStages; ++s) {
        const FsKey::Stage& st = k.stage[s];
        if (st.texEnable) for (int j = 0; j < 4; ++j) tex[j] = 1u << (4 * (st.texMap & 7) + ((st.texSwap >> (2 * j)) & 3));
        uint32_t c = 0, a = 0;
        for (int i = 0; i < 4; ++i) {
            const uint32_t ci = Bits(st.color, i * 4, 4), ai = Bits(st.alpha, 4 + i * 3, 3);
            if (ci < 8) c |= (ci & 1) ? ra[ci >> 1] : rc[ci >> 1];
            else if (ci == 8) c |= tex[0] | tex[1] | tex[2];
            else if (ci == 9) c |= tex[3];
            if (ai < 4) a |= ra[ai];
            else if (ai == 4) a |= tex[3];
        }
        rc[Bits(st.color, 22, 2)] = c;
        ra[Bits(st.alpha, 22, 2)] = a;
    }
    return rc[Bits(k.stage[k.numStages - 1].color, 22, 2)];
}
void Keys() {
    std::mt19937 r(61);
    unsigned missed = 0, grown = 0, colour = 0, fewer = 0, plainDiffers = 0;
    for (int n = 0; n < 200000; ++n) {
        FsKey k{};
        k.numStages = static_cast<uint8_t>(1 + r() % 6);
        for (int s = 0; s < k.numStages; ++s) {
            FsKey::Stage& st = k.stage[s];
            st.color = r() & 0xFFFFFF;
            st.alpha = r() & 0xFFFFFF;
            st.texEnable = r() % 3 != 0;
            st.texMap = static_cast<uint8_t>(r() % 3);
            st.texSwap = r() % 4 ? 0xE4 : static_cast<uint8_t>(r());
        }
        const uint32_t live = FsTexChannels(k); // (the output alpha is used: every input counts, with the rule or without)
        FsAlphaLiveModeForTest(0);
        plainDiffers += FsTexChannels(k) != live;
        k.setAlphaDead(1);
        const uint32_t before = FsTexChannels(k);
        FsAlphaLiveModeForTest(1);
        const uint32_t now = FsTexChannels(k), needs = ColourTaint(k);
        FsAlphaLiveModeForTest(-1);
        missed += (needs & ~now) != 0;
        grown += (now & ~before) != 0;
        fewer += now != before;
        // (a texel component reaches the colour through TEXC exactly as before: only alpha inputs are looked at)
        uint32_t texc = 0;
        int map = -1; uint8_t swap = 0xE4;
        for (int s = 0; s < k.numStages; ++s) {
            const FsKey::Stage& st = k.stage[s];
            if (st.texEnable) { map = st.texMap; swap = st.texSwap; }
            for (int i = 0; i < 4 && map >= 0; ++i)
                if (Bits(st.color, i * 4, 4) == 8) for (int j = 0; j < 3; ++j) texc |= 1u << (4 * map + ((swap >> (2 * j)) & 3));
        }
        colour += (texc & ~now) != 0;
    }
    std::printf("keys: 200000 random alpha-dead keys: %u read fewer channels than before\n", fewer);
    Check(missed == 0, "no channel that can reach the colour is left out");
    Check(grown == 0 && colour == 0, "never more channels than before, every colour input kept");
    Check(plainDiffers == 0, "a key whose alpha is used counts as before");
    Check(fewer > 1000, "the rule does something");
}

// ---- part 2
extern "C" void cw_init(void); // (tests/vgx_coldwater_game.cpp)
extern "C" void cw_frame(int n, int kind);
extern "C" void cw_new_scene(void);
extern "C" void cw_warm(void);
extern "C" const uint8_t* hx_resolve(uint32_t a, uint32_t* avail);
bool g_names = false;
uint64_t Hash(const std::vector<uint8_t>& p) {
    uint64_t h = 14695981039346656037ull;
    for (uint8_t b : p) h = (h ^ b) * 1099511628211ull; // (all four channels)
    return h;
}
// The compiled files of the shaders this picture used first ("<v|f>/<HH>/<HASH>.gxp", as the package and the "pack-miss:" lines name them).
void Names(const CmdBuf& b) {
    for (const ShaderSource* s : b.shaders) {
        const std::string t = "#version 100\n" + s->text;
        const unsigned long long h = XXH3_64bits(t.data(), t.size());
        std::printf("shader %c/%02X/%llX.gxp\n", s->fragment ? 'f' : 'v', static_cast<unsigned>(h >> 56), h);
    }
}
}
extern "C" void hx_fifo_drain(const uint8_t* base, uint8_t** ptr) { // (as platform/src/gx/vgx_galaxy.cpp hands the FIFO over)
    const uint32_t n = static_cast<uint32_t>(*ptr - base);
    uint32_t done = 0;
    while (done < n) {
        const uint32_t used = ProcessStream(base + done, n - done, false);
        if (used == 0) break;
        done += used;
    }
    if (done < n) std::memmove(const_cast<uint8_t*>(base), base + done, n - done);
    *ptr = const_cast<uint8_t*>(base) + (n - done);
}

int main() {
    Keys();
    const int rw = std::getenv("CW_W") ? std::atoi(std::getenv("CW_W")) : 640, rh = std::getenv("CW_H") ? std::atoi(std::getenv("CW_H")) : 456;
    Check(host::CreateContext(), "GLES context");
    Check(backend::Init(rw, rh), "production backend init");
    if (failures) return 1;
    GuestHooks hooks;
    hooks.resolve = &hx_resolve;
    SetGuestHooks(hooks);
    ResetState();
    g.efbW = 640;
    g.efbH = 456;
    QueueSetTarget();
    cw_init();
    if (const char* rung = std::getenv("CW_RUNG")) backend::ForceQualityRung(std::atoi(rung));
    const unsigned swaps0 = backend::DebugEfbSwapsPartial(), conv0 = backend::DebugRawConverts();
    //                  dry   in the water       dry  back in      alpha again  scroll dry no room  next scene
    const int kinds[] = {0, 0, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 3, 1, 1, 2, 2, 0, 4, 1, 1};
    static const char* const names[] = {"dry", "cold", "scroll", "alpha", "no-room"};
    unsigned dryScenes = 0;
    for (int n = 0; n < static_cast<int>(sizeof kinds / sizeof kinds[0]); ++n) {
        const int kind = kinds[n];
        if (n == 18) cw_new_scene();
        if (n == 1 && std::getenv("CW_WARM")) cw_warm(); // (GXV_COLD_WARM, behind the closed screen)
        cw_frame(n, kind);
        const uint32_t id = Pending().copyTex.back().texId;
        if (std::getenv("CW_NAMES")) { std::printf("picture %d %s\n", n, names[kind]); Names(Pending()); }
        if (n == 2) { // (the dive)
            const unsigned fresh = static_cast<unsigned>(Pending().shaders.size());
            std::printf("first cold picture: %u shaders it is the first to use\n", fresh);
            if (std::getenv("CW_WARM")) Check(fresh == 0, "the warm-up behind the closed screen left nothing new for the dive");
        }
        FrontPresent(false, nullptr);
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!backend::DebugReadTexture(id, px, w, h) || w != rw || h != rh) { Check(false, "picture read back"); break; }
        const unsigned scenes = backend::DebugLastFrameScenes();
        if (n == 1) dryScenes = scenes;
        std::printf("picture %d %s scenes=%u hash=%016llx\n", n, names[kind], scenes, static_cast<unsigned long long>(Hash(px)));
        const unsigned alpha = px[(static_cast<size_t>(h / 2) * w + w / 2 + 3) * 4 + 3];
        if (kind == 3) Check(alpha == 255, "a put-back that writes alpha writes the conversion's 1");
        else Check(alpha == 40, "the picture's own alpha stays");
        if (kind == 4) Check(scenes == dryScenes, "a scene heap without room: no copy, no effect");
    }
    std::printf("samples %d, handed over %u, converted later %u\n", backend::EfbSamples(), backend::DebugEfbSwapsPartial() - swaps0, backend::DebugRawConverts() - conv0);
    Check(glGetError() == GL_NO_ERROR, "no GL error");
    return failures ? 1 : 0;
}
