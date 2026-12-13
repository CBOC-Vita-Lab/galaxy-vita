// Exercise one- and two-stage warped materials with the production generator.
#include <GLES3/gl3.h>
#define main fsregs_fixture_main
#include "vgx_fsregs_gl.cpp"
#undef main
#include "vgx_water.h"
#include "vgx_keys27.h"

namespace {
vgx::FsKey Fixture(int index) {
    vgx::FsKey k;
    k.numStages = index ? 2 : 1;
    k.numTexGens = 1 + k.numStages;
    k.setTexVec2(1);
    k.numIndStages = 1;
    k.ind[0].texCoord = k.ind[0].texMap = index == 2 ? 2 : 1;
    k.ind[0].pad[0] = 1;
    k.setIndPre(index == 2 ? 2 : 1);
    k.stage[k.indPre()-1].ind = 0x270;
    auto& a = k.stage[0];
    auto& b = k.stage[1];
    a.texEnable = 1;
    a.rasChan = 0;
    if (!index) {
        a.color = 0x08fa8e; a.alpha = 0x08dff0; a.kcsel = 12; a.kasel = 28;
    } else {
        b.texEnable = 1;
        if (index == 1) {
            a.color = 0x28f88f; a.alpha = 0x01bff0;
            b.color = 0x1a2e0f; b.alpha = 0x089ff0;
            b.texMap = b.texCoord = 2; b.kcsel = 12; b.lodBias = 1;
        } else {
            a.color = 0x08e28a; a.alpha = 0x08f2f0;
            b.color = 0x08e280; b.alpha = 0x08f280;
            b.texMap = b.texCoord = 1; b.rasChan = 0;
            a.kcsel = b.kcsel = 12;
            k.inWrap = 1;
            k.setPreWrap(2);
        }
    }
    return k;
}

#ifdef VGX_MASK_WARP_TEST
// Mesa can expose explicit fragment LOD in GLES 3 without the ES 2
// extension. Change only the interface and intrinsic spellings in both
// fixture programs; keep the generator's math and control flow verbatim.
void Adapt300(std::string& vs, std::string& fs) {
    auto replace = [](std::string& text, const std::string& before, const std::string& after) {
        size_t at = 0;
        while ((at = text.find(before,at)) != std::string::npos) {
            text.replace(at,before.size(),after);
            at += after.size();
        }
    };
    replace(vs,"attribute ","in ");
    replace(vs,"varying ","out ");
    replace(fs,"varying ","in ");
    replace(fs,"gl_FragColor","resultColor");
    replace(fs,"#extension GL_EXT_shader_texture_lod : require\n","");
    replace(fs,"texture2DLodEXT(","textureLod(");
    replace(fs,"texture2D(","texture(");
    vs.insert(0,"#version 300 es\n");
    fs.insert(0,"#version 300 es\nout highp vec4 resultColor;\n");
}

void CheckMaskedWarp(GLuint grey[2], GLuint maskTexture) {
    using namespace vgx;
    const FsKey key = Fixture(1);
    RenderState rs;
    rs.blend = rs.depthTest = 1;
    rs.blendSrc = BF_SRC_ALPHA;
    rs.blendDst = BF_INV_SRC_ALPHA;
    rs.alphaWrite = 0;
    TexBind t[8]{};
    t[0].texId = 1; t[1].texId = 2; t[2].texId = 3;
    t[2].minFilter = FILT_LIN_MIP_LIN;
    uint32_t bp[9]{};
    bp[6] = 512; bp[7] = 512 << 11;
    auto choose = [&](const FsKey& k, const RenderState& state, unsigned mask = 7, unsigned excluded = 0) {
        return water::ClassifyWarp(k, bp, mask, t, [&](unsigned id) { return id != excluded; }, &state);
    };
    auto sk = key;
    sk.setScalarWarp(water::kMaskedWarp);
    ShaderSource standard, unavailable;
    GenerateFragmentShader(key, standard);
    GenerateFragmentShader(sk, unavailable);
    Require(choose(key,rs) == 2 && !unavailable.scalarSampling && unavailable.text == standard.text,
            "no explicit LOD support: refuse branch and diagnostic");
    const char* ext = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    const bool hasExt = ext && (" " + std::string(ext) + " ").find(" GL_EXT_shader_texture_lod ") != std::string::npos;
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (!hasExt && !(version && std::strstr(version,"OpenGL ES 3."))) {
        std::printf("SKIP masked warp: neither EXT_shader_texture_lod nor GLES 3 (%s); no early-out image evidence\n",
                    version ? version : "unknown");
        return;
    }
    auto adapt = hasExt ? nullptr : Adapt300;
    water::maskLodAvailable = true;
    Require(choose(key,rs) == water::kMaskedWarp, "masked warp selected");
    Require(choose(key,rs,7,1) == 1 && !choose(key,rs,7,2), "both single-level intensity proofs required");
    for (unsigned i = 0; i < 8; ++i)
        Require(choose(key,rs,7 ^ (1u << i)) != water::kMaskedWarp, "full live texture mask");
    for (unsigned i = 0; i < 3; ++i) {
        auto saved = t[i];
        t[i].texId = 0;
        Require(choose(key,rs) != water::kMaskedWarp, "missing binding");
        t[i] = saved;
        if (i == 2) continue;
        t[i].lodSteps = 1;
        Require(choose(key,rs) == 2, "biased LOD0");
        t[i] = saved; t[i].magFilter = FILT_NEAR;
        Require(choose(key,rs) == 2, "different min/mag");
        t[i] = saved; t[i].minFilter = FILT_LIN_MIP_LIN;
        Require(choose(key,rs) == 2, "potential AF or mips");
        t[i] = saved; t[i].texId = t[2].texId;
        Require(choose(key,rs) == 2, "mask aliases warp");
        t[i] = saved;
    }
    t[1].texId = t[0].texId;
    Require(choose(key,rs) == water::kMaskedWarp, "shared single-level texture");
    t[1].texId = 2;
    for (auto field : {&RenderState::blend, &RenderState::blendSrc, &RenderState::blendDst, &RenderState::blendEq,
                       &RenderState::colorWrite, &RenderState::alphaWrite, &RenderState::depthWrite, &RenderState::dstAlphaZero}) {
        auto bad = rs;
        bad.*field ^= 1;
        Require(choose(key,bad) == 2, "render state change invalidates path");
    }
    for (int i = 4; i < 24; ++i) {
        auto bad = key; bad.stage[1].alpha ^= 1u << i;
        Require(choose(bad,rs) == 2, "final alpha change invalidates path");
    }
    auto bad = key;
    bad.stage[0].lodBias = 1; Require(choose(bad,rs) == 2, "displaced sampler bias");
    bad = key; bad.stage[1].texCoord = 1; Require(choose(bad,rs) == 2, "scaled indirect UV");
    bad = key; bad.stage[1].texCoord = 3; Require(!choose(bad,rs), "out of range UV");
    bad = key; bad.stage[1].texEnable = 0; Require(choose(bad,rs) == 2, "disabled final sampler");
    bad = key; bad.stage[1].ind = 0x270; Require(!choose(bad,rs), "dependent final read");
    bad = key; bad.stage[1].alpha ^= 0x1000;
    bad.setScalarWarp(water::kMaskedWarp);
    GenerateFragmentShader(bad, unavailable);
    Require(!unavailable.scalarSampling && unavailable.text.find("vgx_mask") == std::string::npos,
            "invalid stored variant also refused by generator");

    // Exercise a flat authored-style chain and spatial masks crossing
    // pixel quads, including tiny nonzero opacity and channel exchange.
    unsigned matches = 0, changedZero = 0, visible = 0, faint = 0;
    for (int spatial : {0,1}) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D,maskTexture);
        for (int l = 0; l <= 5; ++l) {
            const int size = 32 >> l;
            const uint8_t levels[] = {0,17,170,238,255,255};
            std::vector<uint8_t> pixels(size*size*4);
            for (int j = 0; j < size * size; ++j) {
                const int x = j % size, y = j / size;
                pixels[j*4] = spatial ? (y < size/2 ? 0 : 255) : levels[l];
                pixels[j*4+1] = 107;
                pixels[j*4+2] = 191;
                pixels[j*4+3] = spatial ? (x < size/3 ? 0 : x < 2*size/3 ? 1 : 229) : levels[l];
            }
            glTexImage2D(GL_TEXTURE_2D,l,GL_RGBA,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        }
        for (int swap : {0,1}) {
            auto base = key;
            if (swap) {
                base.stage[1].texSwap = 0x27; // alpha from red, red from alpha
                base.stage[1].color = PackC(8,0,15,15); // visibly consume the same mask sample in RGB
            }
            auto fast = base;
            fast.setScalarWarp(water::kMaskedWarp);
            FsKey fallback;
            Require(keys27::ExactGeneral(fast,fallback) && !std::memcmp(&base,&fallback,sizeof base), "general fallback");
            ShaderSource full, branch;
            GenerateFragmentShader(base,full);
            GenerateFragmentShader(fast,branch);
            Require(full.texMask == 7 && full.texMask == branch.texMask && full.nTev == branch.nTev &&
                    full.nTevCanon == branch.nTevCanon && !std::memcmp(full.tevSrc,branch.tevSrc,sizeof full.tevSrc),
                    "unchanged sampler and uniform interface");
            auto first = branch.text.find("texture2D(u_tex2");
            auto test = branch.text.find("if (vgx_mask.a == 0.0)");
            Require(branch.scalarSampling == water::kMaskedWarp && first < test &&
                    branch.text.find("texture2D(",first+1) == std::string::npos &&
                    branch.text.find("VGX_LOD0(u_tex1",test) != std::string::npos &&
                    branch.text.find("VGX_LOD0(u_tex0",test) != std::string::npos,
                    "one original mask lookup, two explicit LOD reads after branch");
            for (auto filter : {GL_LINEAR,GL_NEAREST}) {
                for (int i = 0; i < 2; ++i) {
                    glActiveTexture(GL_TEXTURE0+i);
                    glBindTexture(GL_TEXTURE_2D,grey[i]);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
                }
                for (int j = 0; j < 8; ++j) {
                    float data[128]{};
                    const auto n = BuildDistinctCanonicalTev(base,false,data,j+11);
                    data[4] = .94f; data[5] = .30f; data[6] = .67f;
                    data[16] = .22f; data[17] = .85f; data[18] = .76f;
                    data[44] = data[49] = std::ldexp(1.f,(j%4)-2);
                    data[45] = data[46] = data[48] = data[50] = 0;
                    data[102] = j*.75f - .5f;
                    IndPreValues(base,data+44,256,256,data+108);
                    auto a = RenderVariant(base,full,data,n,false,adapt);
                    auto b = RenderVariant(fast,branch,data,n,false,adapt);
                    for (size_t p = 0; p < a.size(); p += 4) {
                        Require(a[p+3] == b[p+3], "alpha identical");
                        if (a[p+3]) {
                            Require(!std::memcmp(&a[p],&b[p],4), "surviving source RGBA identical");
                            ++visible; faint += a[p+3] == 1;
                        } else if (std::memcmp(&a[p],&b[p],3)) {
                            Require(!(b[p] || b[p+1] || b[p+2]), "branch returns transparent black");
                            ++changedZero;
                        }
                    }
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
                    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
                    a = RenderVariant(base,full,data,n,false,adapt);
                    b = RenderVariant(fast,branch,data,n,false,adapt);
                    Require(!MaxDelta(a,b), "masked blend bit-exact");
                    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                    glDisable(GL_BLEND);
                    ++matches;
                }
            }
        }
    }
    Require(changedZero && visible && faint, "branch, visible and 1/255 alpha controls exercised");
    std::printf("PASS masked warp %s: %u exact blended pairs, %u zero-alpha RGB changes, %u visible (%u faint)\n",
                hasExt ? "EXT" : "GLES 3 test adapter",matches,changedZero,visible,faint);
}
#endif
}

int main() {
    using namespace vgx;
    Require(host::CreateContext(), "GLES context");
    GLuint target, fbo, textures[8], grey[2];
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "draw target");
    glViewport(0, 0, kW, kH);
    glDisable(GL_DITHER);
    CreateMipTextures(textures);
    glGenTextures(2, grey);
    for (unsigned i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, grey[i]);
        std::vector<uint8_t> pixels(256*256*4);
        for (unsigned j = 0; j < 256*256; ++j)
            std::memset(pixels.data() + j*4, (13*j + 59*(j/256) + i*97) & 255, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    FsRegsModeForTest(1);
    TexBind binds[8]{};
    for (unsigned i = 0; i < 8; ++i) binds[i].texId = i+1;
    unsigned matches = 0, wrongMatrix = 0, wrongOffset = 0, wrongTarget = 0;
    for (int material = 0; material < 3; ++material) {
        const unsigned beforeMatrix = wrongMatrix, beforeOffset = wrongOffset, beforeTarget = wrongTarget;
        const auto key = Fixture(material);
        const unsigned off = key.ind[0].texMap, map = key.stage[key.indPre()-1].texMap;
        uint32_t bp[9]{};
        bp[6] = 512; bp[7] = 512 << 11;
        bool i8offset = true, i8target = false;
        auto select = [&](const FsKey& k, unsigned mask = 255) {
            return water::ClassifyWarp(k, bp, mask, binds, [&](unsigned id) {
                return (i8offset && id == off + 1) || (i8target && id == map + 1);
            });
        };
        Require(select(key) == 1 && !select(key, 255 ^ (1u << off)) && !select(key, 255 ^ (1u << map)), "live bindings");
        i8target = true;
        Require(select(key) == 2, "both proved intensity");
        i8offset = false;
        Require(select(key) == 0, "HD replacement refuses scalar offset");
        i8offset = true;
        for (int i = 6; i < 9; ++i) for (int bit = 0; bit < 22; ++bit) {
            bp[i] ^= 1u << bit;
            Require(!select(key), "matrix change invalidates variant before memo hit");
            bp[i] ^= 1u << bit;
        }
        auto bad = key;
        bad.ind[0].texCoord = key.numTexGens; Require(!select(bad), "invalid offset UV");
        bad = key; bad.texProjMask = 1; Require(!select(bad), "projection");
        bad = key; bad.stage[key.indPre()-1].ind |= 1u<<20; Require(!select(bad), "carry");
        bad = key; bad.stage[0].rasChan = 5; Require(!select(bad), "bump alpha");
        bad = key; bad.setIndPre(0); Require(!select(bad), "no precomputed offset");
        bad = key; bad.stage[0].ind = 0; bad.stage[1].ind = 0; Require(!select(bad), "no warp");
        ShaderSource standard;
        GenerateFragmentShader(key, standard);
        for (unsigned kind : {1u,2u}) {
            FsKey variant = key, fallback;
            variant.setScalarWarp(kind);
            Require(keys27::ExactGeneral(variant,fallback) && !std::memcmp(&key,&fallback,sizeof key), "fallback identity");
            Require(keys27::Shape(key) == keys27::Shape(variant), "same structural key");
            ShaderSource fast;
            GenerateFragmentShader(variant, fast);
            Require(fast.scalarSampling == kind && fast.text.find("float ind0") != std::string::npos, "real scalar variant emitted");
            Require(fast.texMask == standard.texMask && fast.nTev == standard.nTev &&
                    fast.nTevCanon == standard.nTevCanon && !std::memcmp(fast.tevSrc, standard.tevSrc, sizeof fast.tevSrc), "uniform and sampler compatibility");
            auto bind = [](unsigned slot, unsigned id) {
                glActiveTexture(GL_TEXTURE0 + slot);
                glBindTexture(GL_TEXTURE_2D,id);
            };
            for (unsigned i = 0; i < 8; ++i) bind(i,textures[i]);
            bind(off,grey[0]);
            if (kind == 2) bind(map,grey[1]);
            for (int j = 0; j < 16; ++j) {
                float data[128]{};
                const auto n = BuildDistinctCanonicalTev(key,false,data,j+11);
                // Keep the signed, doubled color interpolation away from
                // an all-black clamp in the two-stage fixture.
                if (material == 1) {
                    data[4] = .94f; data[5] = .30f; data[6] = .67f;
                    data[16] = .22f; data[17] = .85f; data[18] = .76f;
                }
                data[44] = data[49] = std::ldexp(1.f,(j%4)-2);
                data[45] = data[46] = data[48] = data[50] = 0;
                IndPreValues(key,data+44,256,j%2 ? 128 : 256,data+108);
                auto differs = [&] {
                    return MaxDelta(RenderVariant(key,standard,data,n,false),RenderVariant(variant,fast,data,n,false)) != 0;
                };
                Require(!differs(), "filtered warped output identical");
                ++matches;
                bind(off,textures[off]); wrongOffset += differs(); bind(off,grey[0]);
                if (kind == 2) { bind(map,textures[map]); wrongTarget += differs(); bind(map,grey[1]); }
                data[48] = .125f; wrongMatrix += differs();
            }
        }
        Require(wrongMatrix > beforeMatrix && wrongOffset > beforeOffset && wrongTarget > beforeTarget,
                "each material is sensitive to the matrix and both inputs");
    }
    Require(wrongMatrix && wrongOffset && wrongTarget, "all negative controls observed");
    std::printf("PASS scalar warp: %u exact RGBA pairs; changed images with invalid matrix %u, offset %u, target %u\n",
                matches, wrongMatrix, wrongOffset, wrongTarget);
#ifdef VGX_MASK_WARP_TEST
    CheckMaskedWarp(grey,textures[2]);
#endif
}
