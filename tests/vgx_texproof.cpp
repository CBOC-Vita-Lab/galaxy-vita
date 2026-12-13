// Exercise the proof with the real front-end texture cache and null backend.
#include "vgx_state.h"
#include "vgx_hle.h"
#include "vgx_texproof.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

namespace {
void Require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}
bool Override(const vgx::TexReplaceQuery&, vgx::TexUpload& up) {
    // Even a replacement masquerading as a valid I8 upload is not trusted.
    up.format = vgx::TF_I8;
    up.levels.emplace_back(size_t(up.width) * up.height, 42);
    return true;
}
void Patch(uint64_t, unsigned, unsigned, uint8_t* rgba) { rgba[1] = rgba[0] ^ 255; }

// Real BP writes and draw resolution. Changes to C0 do not change the
// ordinary shader ID, so failing to revisit its proof would keep kind 5.
int TailState(bool enabled) {
    using namespace vgx;
    alignas(4096) static uint8_t list[4096] = {0x61,0xe3,0x0f,0xf0,0xff}; // G=B=255
    hle::RegisterGuestRam(list,sizeof list);
    ResetState();
    const auto bp = [](unsigned reg, unsigned value) { WriteBP((reg << 24) | value); };
    WriteXFReg(0x1043,2);
    bp(0x00,5 | (3u<<10) | (1u<<16));
    bp(0x27,2 | (2u<<3));
    bp(0x28,64 | (72u<<12));
    bp(0x29,99 | (89u<<12));
    bp(0x13,0x270);
    bp(6,102 | (1u<<22)); bp(7,102u<<11); bp(8,1u<<22);
    bp(0x40,7); bp(0x41,9 | (4u<<8) | (5u<<5));
    bp(0xf3,0x640000); bp(0xf6,4); bp(0xf7,14);
    unsigned reg = 0xc0;
    for (unsigned value : {0x008fff,0x009ff0,0x30f80f,0x10f070,0x070320,0x00f670,0x08f840,0x001ff0})
        bp(reg++,value);
    bp(0xe2,40 | (20u<<12)); bp(0xe3,40 | (40u<<12));
    bp(0xe4,200 | (255u<<12)); bp(0xe5,210 | (230u<<12));
    std::vector<uint8_t> images(4*128*128);
    g.bpTexStale = 0;
    for (unsigned m = 0; m < 4; ++m) {
        auto& slot = g.tex[m];
        slot.valid = true;
        slot.avail = 128*128;
        slot.obj.data = images.data() + m*slot.avail;
        slot.obj.width = slot.obj.height = 128;
        slot.obj.format = 1;
        slot.obj.minFilter = FILT_LINEAR;
    }
    unsigned draws = 0;
    auto check = [&](unsigned want) {
        const float tri[] = {-1,-1,-.5f,0,0,0, 1,-1,-.5f,0,1,0, 0,1,-.5f,0,.5f,1};
        DrawDecoded(0x90,VL_TEX0,reinterpret_cast<const uint8_t*>(tri),3);
        Require(!Pending().draws.empty(),"resolved draw");
        const auto& draw = Pending().draws.back();
        for (const auto* src : Pending().shaders) if (src->fragment && src->id == draw.fsId) {
            if (src->scalarSampling != want)
                std::fprintf(stderr,"draw %u wanted %u got %u; shader:\n%s\n",draws,want,src->scalarSampling,src->text.c_str());
            Require(src->scalarSampling == want,"sibling tracks live proof");
            ++draws;
            return;
        }
        Require(false,"draw program present");
    };
    const unsigned neutral = enabled ? 5 : 3;
    check(neutral); check(neutral);
    for (unsigned c = 0; c < 256; ++c) {
        bp(0xe2,c | (20u<<12)); check(3);
        bp(0xe3,c | (c<<12)); check(neutral); check(neutral);
        bp(0xe3,c | ((c^1u)<<12)); check(3); check(3);
        bp(0xe3,c | (c<<12)); check(neutral);
    }
    bp(0xe2,256 | (20u<<12)); check(TevOorTracked() ? 0 : 3);
    bp(0xe2,255 | (20u<<12)); check(neutral);
    bp(0xe5,210 | (256u<<12)); check(TevOorTracked() ? 0 : 3);
    bp(0xe5,210 | (230u<<12)); check(neutral);
    bp(7,103u<<11); check(0);
    bp(7,102u<<11); check(neutral);
    bp(0xe3,255 | (254u<<12)); check(3);
    hle::NotifyGuestWrite(list,5);
    Require(StateListCall(list,5),"TEV state list accepted");
    check(neutral);
    bp(0xe3,255 | (254u<<12)); check(3);
    Require(StateListFastHit(list,5),"cached TEV replay");
    check(neutral);
    std::printf("PASS projected scalar proof: %u resolved draws, tail %d\n",draws,int(enabled));
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    using namespace vgx;
    setenv("GXV_LA88", "2", 1);
    setenv("GXV_TEX_IDREUSE", "1", 1);
    setenv("GXV_TEX_IDQUAR", "0", 1);
    setenv("GXV_TEXMEMO", "0", 1);
    const bool tail = argc > 1 && std::strcmp(argv[1],"tail") == 0;
    const bool compression = argc > 1 && !tail;
    setenv("GXV_TEX_COMPRESS", compression ? "1" : "0", 1);
    setenv("GXV_TEX_COMPRESS_CACHE", "0", 1);
    setenv("GXV_TEX_COMPRESS_IA", "0", 1);
    if (tail) return TailState(argc > 2);
    ResetState();
    g.bpTexStale = 0;
    std::vector<uint8_t> bytes(128*128*2, 47);
    auto& slot = g.tex[0];
    slot.valid = true;
    slot.avail = bytes.size();
    slot.obj.data = bytes.data();
    slot.obj.width = slot.obj.height = 128;
    slot.obj.format = 1;
    slot.obj.minFilter = FILT_LINEAR;
    const auto resolve = [] {
        TexBind bind;
        uint16_t w, h;
        Require(ResolveTexture(0, bind, w, h) && bind.texId, "real bind");
        return bind.texId;
    };
    const uint32_t id = resolve();
    if (compression) {
        Require(Pending().uploads.back().format == TF_I8 && !TexSingleIntensity(id),
                "no proof while asynchronous conversion is enabled");
        std::puts("PASS: compression mode stays on the unrestricted shader");
        return 0;
    }
    Require(TexSingleIntensity(id) && Pending().uploads.back().format == TF_I8, "original I8");
    Require(resolve() == id && Pending().uploads.size() == 1 && TexSingleIntensity(id), "cache hit");
    SetTextureReplaceHook(Override, FILT_LIN_MIP_NEAR);
    ++bytes[0];
    Require(resolve() == id && !TexSingleIntensity(id), "replacement invalidates proof");
    SetTextureReplaceHook(nullptr, FILT_LIN_MIP_NEAR);
    ++bytes[0];
    Require(resolve() == id && TexSingleIntensity(id), "original restored");
    SetTexturePatchHook(Patch);
    ++bytes[0];
    Require(resolve() == id && !TexSingleIntensity(id), "RGBA patch invalidates proof");
    SetTexturePatchHook(nullptr);
    ++bytes[0];
    Require(resolve() == id && TexSingleIntensity(id), "patch removed");

    const void* lo = bytes.data();
    const void* hi = bytes.data() + bytes.size();
    Require(TextureCacheSceneGone(&lo, &hi, 1, 1).freed == 1 && !TexSingleIntensity(id), "release clears proof");
    slot.obj.format = 2;
    Require(resolve() == id && !TexSingleIntensity(id), "IA4 reuses id without inheriting proof");
    slot.obj.format = 1;
    slot.obj.mipmap = 1;
    slot.obj.maxLod = 1;
    slot.obj.minFilter = FILT_LIN_MIP_NEAR;
    Require(!TexSingleIntensity(resolve()), "mipmapped I8 is not single intensity");
    slot.obj.mipmap = 0;
    slot.obj.minFilter = FILT_LINEAR;
    Require(TexSingleIntensity(resolve()), "new single-level I8");
    const uint32_t copy = AcquireCopyTexture(bytes.data(), 128, 128, 1);
    Require(resolve() == copy && !TexSingleIntensity(copy), "EFB copy shadows original");

    TexUpload up = Pending().uploads.back();
    Require(up.format == TF_I8, "valid proof fixture");
    up.texId = 65535;
    texproof::Record(up, true);
    Require(TexSingleIntensity(up.texId), "highest tracked id");
    up.levels[0].pop_back();
    texproof::Record(up, true);
    Require(!TexSingleIntensity(up.texId), "short data rejected");
    up.levels[0].push_back(0);
    up.genMips = true;
    texproof::Record(up, true);
    Require(!TexSingleIntensity(up.texId), "generated mips rejected");
    up.genMips = false;
    for (uint32_t invalid : {0u, 65536u, UINT32_MAX}) {
        up.texId = invalid;
        texproof::Record(up, true);
        Require(!TexSingleIntensity(invalid), "out of range fails closed");
    }
    std::puts("PASS: I8 upload proof, replacement, patching, id reuse, mips, EFB copies and invalid data");
}
