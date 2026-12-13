// Run the real upload classifier, bind cache and AF transitions with the Vita GL stub.
#define main stage_warm_test_main
#include "vgx_stage_warm.cpp"
#undef main

static unsigned authored = 0;
extern "C" void vgxvita_uploadAuthoredI4Mips(unsigned, unsigned, unsigned, const void* const*) { ++authored; }
extern "C" void vglTexAnisoOff(GLboolean) {}

#if defined(PORT_RUNTIME_DIAGNOSTICS) && PORT_RUNTIME_DIAGNOSTICS
namespace {
alignas(64) uint8_t backing[21824 + 64];
enum Fail { None, Allocate, Misalign, Descriptor, Refuse };
Fail fail = None;
unsigned attempts = 0, releases = 0, installed = 0;
}
extern "C" int vgxvita_uploadFlatI8(GLuint name, const flatmip::I8Chain* plan) {
    Require(name && plan && plan->width == 128 && plan->count == 5, "name and geometry");
    ++attempts;
    return flatmip::InstallI8(*plan, [](unsigned align, unsigned bytes) -> void* {
        Require(align == 64 && bytes == 21824, "aligned allocation of the exact chain");
        std::memset(backing,0x5e,sizeof backing);
        return fail == Allocate ? nullptr : backing + (fail == Misalign);
    }, [](const void* p) {
        Require(p == backing, "reject misalignment before probing");
        return fail != Descriptor;
    }, [](void* p) {
        Require(p == backing + (fail == Misalign), "release only our allocation");
        ++releases;
    }, [](void* p) {
        Require(p == backing && (fail == None || fail == Refuse), "handoff after all checks");
        size_t off = 0;
        constexpr unsigned values[] = {0,17,170,238,255};
        for (unsigned l = 0; l < 5; ++l) {
            const size_t size = 16384u >> (2*l);
            Require(!(off & 63u), "level alignment");
            for (size_t i = 0; i < size; ++i) Require(backing[off+i] == values[l], "every uploaded texel");
            off += size;
        }
        for (size_t i = off; i < sizeof backing; ++i) Require(backing[i] == 0x5e, "no write after chain");
        if (fail == Refuse) return false;
        ++installed;
        return true;
    });
}
#endif

int main(int argc, char** argv) {
    bool enabled = false, compact = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i],"flat")) enabled = true;
        else if (!std::strcmp(argv[i],"compact")) compact = true;
        else Require(false, "unknown test option");
    }
    if (compact) setenv("GXV_FLAT_I8", "1", 1);
    else unsetenv("GXV_FLAT_I8");
    setenv("GXV_LA88", "2", 1);
    setenv("GXV_AUTHORED_I4_MIPS", "1", 1);
    setenv("GXV_FLAT_MIP", enabled ? "1" : "0", 1);
    setenv("GXV_MIPCLAMP", "1", 1);
    setenv("GXV_TEX_SWIZZLE", "0", 1);
    Require(Init(32, 32), "initialization");
    RegisterAll();
    DrawRec r;
    r.vsId = 2;
    r.fsId = 7;
    g_fsrc[7].scalarSampling = 4;
    AlStandAdd(2, 7);
    Require(!g_alStand.byVs.count(2), "proof-dependent warp is not a generic stand-in");
    AlStandAdd(2, 8);
    Require(g_alStand.byVs.at(2).size() == 1, "ordinary stand-in remains available");
    Require(!AlStandIn(r) && !ScalarFallback(r), "no unrelated program for the masked warp");
    FsKey k;
    k.setScalarWarp(4);
    keys27::SetGeneral(7, 8, keys27::kScalarWarp, k);
    const auto* original = &GetProgram(2, 8, false, nullptr);
    Require(original->ok && ScalarFallback(r) == original, "exact general fallback");
    g_fsrc[8].texMask ^= 2;
    Require(!ScalarFallback(r), "mismatched sampler mask refused");
    g_fsrc[8].texMask ^= 2;
    --g_fsrc[8].nTevCanon;
    Require(!ScalarFallback(r), "mismatched canonical block refused");
    TexUpload up;
    up.texId = 4;
    up.preserveI4Mips = true;
    up.width = up.height = 128;
    up.authored = 5;
    for (unsigned value : {0, 17, 170, 238, 255}) {
        const size_t side = 128u >> up.levels.size();
        up.levels.emplace_back(side * side * 4, value);
    }
    Require(flatmip::UniformLevels(up), "different values between uniform levels");
    for (auto& level : up.levels) {
        for (const size_t at : {size_t(0),level.size()/2,level.size()-1}) {
            level[at] ^= 1;
            Require(!flatmip::UniformLevels(up), "a spatial difference in any channel of any level");
            level[at] ^= 1;
        }
    }
    auto bad = up;
    bad.levels.back().pop_back(); Require(!flatmip::UniformLevels(bad),"short payload");
    bad = up; bad.genMips = true; Require(!flatmip::UniformLevels(bad),"generated chain");
    bad = up; bad.autoMip = true; Require(!flatmip::UniformLevels(bad),"automatic chain");
    bad = up; bad.player = true; Require(!flatmip::UniformLevels(bad),"player");
    bad = up; bad.authored = 4; Require(!flatmip::UniformLevels(bad),"unauthored tail");
    bad = up; bad.mirrorWrap = true; Require(!flatmip::UniformLevels(bad),"mirror");
    bad = up; bad.preserveI4Mips = false; Require(!flatmip::UniformLevels(bad),"no native preservation");

    const auto live = g_stats.textureBytesLive;
    Upload(up);
    Tex& t = TexSlotFor(up.texId);
#if defined(PORT_RUNTIME_DIAGNOSTICS) && PORT_RUNTIME_DIAGNOSTICS
    const bool packed = compact;
    Require(attempts == unsigned(packed) && installed == attempts && !releases, "off by default; driver owns successful upload");
    Require(t.ledgerFormat == (packed ? TF_I8 : TF_RGBA8), "ledger format");
    bad = up;
    for (size_t l = 0; l < up.levels.size(); ++l) {
        for (unsigned c = 0; c < 4; ++c) {
            auto& level = bad.levels[l];
            for (size_t i = c; i < level.size(); i += 4) level[i] ^= 1;
            Require(flatmip::UniformLevels(bad) && !flatmip::PlanI8(bad).count, "uniform color isn't intensity");
            for (size_t i = c; i < level.size(); i += 4) level[i] ^= 1;
        }
    }
    bad.authored = 6;
    bad.levels.emplace_back(4u * 4u * 4u, 255);
    Require(flatmip::UniformLevels(bad) && !flatmip::PlanI8(bad).count, "exclude short rows");
    Require(!flatmip::I8Chain{256,7}.Bytes() && !flatmip::I8Chain{256,0}.Bytes() &&
            !flatmip::I8Chain{257,2}.Bytes() && !flatmip::I8Chain{96,3}.Bytes() &&
            flatmip::I8Chain{256,6}.Bytes() == 87360, "bounded chain sizes");
#else
    const bool packed = false;
#endif
    Require(authored == unsigned(!packed) && t.flatMip == enabled, "independent sampler and upload gates");
    Require(t.bytes == (packed ? 21824u : 87296u) && g_stats.textureBytesLive == live + t.bytes, "initial storage accounting");
    TexBind b{};
    b.texId = up.texId; b.minFilter = FILT_LIN_MIP_LIN; b.magFilter = FILT_LINEAR;
    b.wrapS = b.wrapT = WRAP_REPEAT;
    g_anisoScopeOn = true;
    g_anisoStartup = 3;
    g_anisoMinSize = 64;
    auto check = [&](unsigned unit, bool cheap, bool scope, bool flat) {
        BindTexture(unit,b,cheap,scope);
        const uint8_t min = cheap ? (flat ? FILT_NEAR_MIP_NEAR : FILT_LIN_MIP_NEAR)
                                  : (flat ? FILT_NEAR_MIP_LIN : FILT_LIN_MIP_LIN);
        Require(t.minF == min && t.magF == (flat ? FILT_NEAR : FILT_LINEAR), "effective filters");
        Require(S.lastBind[unit].minFilter == b.minFilter && S.lastBind[unit].magFilter == b.magFilter,
                "bind shortcut remembers requested filters");
    };
    check(0,false,false,false); // opaque, AF active
    check(1,false,true,enabled);
    check(0,false,false,false); // original unit must rebind after a different unit changed the texture
    check(0,false,true,enabled);
    check(0,true,true,enabled);
    b.wrapT = WRAP_MIRROR;
    check(0,false,true,false);
    b.wrapT = WRAP_CLAMP;
    check(0,false,true,enabled);
#if defined(PORT_RUNTIME_DIAGNOSTICS) && PORT_RUNTIME_DIAGNOSTICS
    if (packed) {
        for (Fail mode : {Allocate,Misalign,Descriptor,Refuse}) {
            fail = mode;
            const auto gen = t.gen, frees = releases, regular = authored;
            Upload(up);
            Require(t.gen != gen && authored == regular+1 && installed == 1, "refusal takes original upload");
            Require(releases == frees + (mode != Allocate), "one release per failed allocation in hand");
            Require(t.ledgerFormat == TF_RGBA8 && t.bytes == 87296 && g_stats.textureBytesLive == live+87296,
                    "fallback metadata");
            check(0,false,true,enabled);
        }
        fail = None;
    }
#endif
    up.levels[3][4] ^= 1;
    Upload(up);
    Require(!t.flatMip && t.bytes == 87296, "a replaced level invalidates the proof");
    check(0,false,true,false);
    up.levels[3][4] ^= 1;
    Upload(up);
    Require(t.bytes == (packed ? 21824u : 87296u), "re-admission");
    check(0,false,true,enabled);
    up.preserveI4Mips = false;
    up.levels.resize(1); up.authored = 1;
    Upload(up);
    Require(!t.flatMip && !t.mips && t.bytes == 65536, "ordinary replacement resets eligibility");
    DeleteTex(t);
    Require(!t.id && !t.bytes && g_stats.textureBytesLive == live, "release retires upload accounting");
    std::printf("PASS flat mip: filter=%d requested I8=%d active I8=%d; AF, wrap, unit cache, replacement, release\n",
                int(enabled), int(compact), int(packed));
}
