// GXV_GREY_LA88 host proof (tools/test_vgx_grey_la88.sh). The front end (ResolveTexture, null back end) with palette textures:
#include "vgx_state.h"
#include "vgx_texdecode.h"
#include "vgx_greyla.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
void La88MipsVerdict(int state);
}
static int quiet = 0;
extern "C" uint32_t port_scene_key() { return 1; }
extern "C" int port_screen_quiet() { return quiet; }
extern "C" void port_log_summary(const char*, ...) {}
extern "C" void port_log(const char*, ...) {}
extern "C" int64_t port_host_time_ns() { return 0; }
extern "C" int port_perf_mode_60() { return 1; }
extern "C" void port_vgx2_boost(int) {}
extern "C" int port_vita_thread_class(int) { return 0; }
extern "C" int port_vita_thread_core3(int, int) { return 0; }
extern "C" void vgx_res_tex_note(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}

static int g_fail = 0;
static void Check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++g_fail; }
}

static uint32_t g_rng = 12345;
static uint8_t Rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return static_cast<uint8_t>(g_rng >> 7); }


// A C8 texture of 8x8 texels through ResolveTexture with a 256-entry palette of the given format; returns the upload and fills `ref`
// with the RGBA8 the old path made (DecodeTexture of the same bytes).
static vgx::TexUpload Resolve(const std::vector<uint8_t>& idx, const std::vector<uint8_t>& pal, uint32_t palFmt, bool mipmapped, std::vector<uint8_t>& ref) {
    static std::vector<std::vector<uint8_t>> keep;
    keep.push_back(idx);
    keep.push_back(pal);
    const std::vector<uint8_t>& I = keep[keep.size() - 2];
    const std::vector<uint8_t>& P = keep.back();
    vgx::ResetState();
    vgx::g.bpTexStale = 0;
    auto& t = vgx::g.tlut[3];
    t.valid = true;
    t.obj.data = P.data();
    t.obj.format = palFmt;
    t.obj.entries = 256;
    t.obj.version = 1;
    auto& slot = vgx::g.tex[0];
    slot.valid = true;
    slot.obj.data = I.data();
    slot.obj.width = slot.obj.height = 8;
    slot.obj.format = 9; // C8
    slot.obj.tlut = 3;
    slot.obj.mipmap = mipmapped ? 1 : 0;
    slot.obj.maxLod = mipmapped ? 3 : 0;
    slot.obj.minFilter = mipmapped ? vgx::FILT_LIN_MIP_LIN : vgx::FILT_LINEAR;
    slot.obj.magFilter = 1;
    slot.avail = static_cast<uint32_t>(I.size());
    ref.assign(8 * 8 * 4, 0);
    vgx::DecodeTexture(I.data(), 8, 8, 9, P.data(), palFmt, 256, ref.data());
    vgx::TexBind bind;
    uint16_t w = 0, h = 0;
    auto& pending = vgx::Pending();
    pending.uploads.clear();
    pending.cmds.clear();
    const bool ok = vgx::ResolveTexture(0, bind, w, h);
    Check(ok && pending.uploads.size() == 1, "one upload");
    return pending.uploads.empty() ? vgx::TexUpload{} : pending.uploads.front();
}

int main(int argc, char** argv) {
    const int mode = argc > 1 ? std::atoi(argv[1]) : 0;
    quiet = 1;
    std::vector<uint8_t> idx(256), greyPal(512), colourPal(512), ref;
    for (int round = 0; round < 40; ++round) {
        for (uint8_t& b : idx) b = Rnd();
        for (int i = 0; i < 256; ++i) { greyPal[i * 2] = Rnd(); greyPal[i * 2 + 1] = Rnd(); } // IA8: alpha, intensity
        for (uint8_t& b : colourPal) b = Rnd();                                                // RGB565 colours
        // 1. an IA8 palette: grey, LA88 when on, the expansion is the old RGBA8 byte for byte
        vgx::TexUpload u = Resolve(idx, greyPal, 0, false, ref);
        if (mode == 0) Check(u.format == vgx::TF_RGBA8 && u.levels.size() == 1 && u.levels[0] == ref, "off: RGBA8 as before");
        else {
            Check(u.format == vgx::TF_LA88 && u.levels.size() == 1 && u.levels[0].size() == 8 * 8 * 2, "on: grey palette goes as LA88");
            std::vector<uint8_t> back(8 * 8 * 4);
            if (u.format == vgx::TF_LA88) vgx::greyla::ExpandLA(u.levels[0].data(), 64, back.data());
            Check(back == ref, "LA88 expanded is the RGBA8 the old path uploaded");
        }
        // 2. a colour palette stays RGBA8 in every mode
        u = Resolve(idx, colourPal, 1, false, ref);
        Check(u.format == vgx::TF_RGBA8 && u.levels.size() >= 1 && u.levels[0] == ref, "colour palette stays RGBA8");
        // 3. mipmapped grey stays RGBA8 (its levels are made by the back end from RGBA8)
        u = Resolve(idx, greyPal, 0, true, ref);
        Check(u.format == vgx::TF_RGBA8, "mipmapped grey palette stays RGBA8");
    }
    // helper properties
    uint8_t px[8] = {10, 10, 10, 200, 7, 7, 8, 255};
    Check(vgx::greyla::IsGrey(px, 1) && !vgx::greyla::IsGrey(px, 2), "IsGrey");
    uint8_t one[8] = {3, 3, 3, 9, 3, 3, 3, 9};
    Check(vgx::greyla::Classify(one, 2).uniform && vgx::greyla::Classify(one, 2).grey && !vgx::greyla::Classify(one, 2).opaque, "Classify");
    std::printf(g_fail ? "vgx_grey_la88: FAIL (%d)\n" : "vgx_grey_la88: PASS (mode %d)\n", g_fail ? g_fail : mode);
    return g_fail ? 1 : 0;
}
