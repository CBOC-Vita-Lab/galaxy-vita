// Exercise the real FS_REGS gather and shader output on mipmapped inputs.
#include <GLES3/gl3.h>
#define main fsregs_main
#include "vgx_fsregs_gl.cpp"
#undef main
#include "vgx_water.h"
#include "vgx_keys27.h"
#include "vgx_ocean_grid.h"
#include "port/ocean_zero.h"
namespace vgx { extern bool g_waterPipeTest; }

static void MeshCheck(const vgx::FsKey& k, const vgx::ShaderSource& shader, const float* data, size_t floats, bool msaa) {
    using namespace vgx::oceangrid;
    struct Point { uint8_t mAlpha = 0; };
    struct Grid {
        Point p[kCapacity];
        const Point* getPoint(unsigned x, unsigned y) const { return p + x * kSide + y; }
    } grid;
    const GLuint prog = Link(MakeVs(k, shader.text), shader.text);
    glUseProgram(prog);
    for (unsigned m = 0; m < 4; ++m) {
        const GLint loc = glGetUniformLocation(prog, ("u_tex" + std::to_string(m)).c_str());
        if (loc >= 0) glUniform1i(loc, m);
    }
    float scratch[128]{};
    glUniform4fv(glGetUniformLocation(prog, "u_tev"), shader.nTev, vgx::FsTevGather(shader, data, floats, scratch));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    GLint resolved = 0, samples = 0;
    GLuint msTarget = 0, msColor = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &resolved);
    if (msaa) {
        glGenFramebuffers(1, &msTarget);
        glBindFramebuffer(GL_FRAMEBUFFER, msTarget);
        glGenRenderbuffers(1, &msColor);
        glBindRenderbuffer(GL_RENDERBUFFER, msColor);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_RGBA8, kW, kH);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor);
        Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "MSAA surface");
        glGetIntegerv(GL_SAMPLES, &samples);
        Require(samples >= 2, "actually multisampled");
    }
    float v[kCapacity][12]{};
    for (int attr = 0; attr < 3; ++attr) {
        glVertexAttribPointer(attr, 4, GL_FLOAT, GL_FALSE, sizeof(v[0]), &v[0][4*attr]);
        glEnableVertexAttribArray(attr);
    }
    uint16_t indices[kMaxRows * kIndices];
    const unsigned n = Indices(kCapacity, 0, indices);
    for (unsigned frame = 0; frame < 12; ++frame) {
        for (unsigned y = 0; y < kSide; ++y) for (unsigned x = 0; x <= kMaxRows; ++x) {
            const unsigned i = x * kSide + y;
            const bool clear = x < 2 || y < frame || y > 19 + (x & 1);
            grid.p[i].mAlpha = clear ? 0 : 120 + (i * 13) % 136;
            v[i][0] = 2.2f * x / kMaxRows - 1.1f;
            v[i][1] = (y - 12.f) * 0.102f + std::sin(float(x+y+frame)) * 0.043f;
            v[i][2] = 0.25f; v[i][3] = v[i][4] = v[i][5] = v[i][6] = 1.f;
            v[i][7] = grid.p[i].mAlpha / 255.f;
        }
        auto render = [&](unsigned mode) {
            if (msaa) glBindFramebuffer(GL_FRAMEBUFFER, msTarget);
            glClearColor(0.1f, 0.7f, 0.2f, 0.75f);
            glClear(GL_COLOR_BUFFER_BIT);
            if (mode == 1) glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, indices);
            else if (mode != 3) for (unsigned r = 0; r < kMaxRows; ++r) {
                uint16_t strip[kVerts];
                for (unsigned i = 0; i < kVerts; ++i) strip[i] = (r + !(i & 1)) * kSide + i/2;
                const auto range = mode == 2 ? port::ocean::FindZeroRange(grid, r) : port::ocean::ZeroRange{};
                if (!range.empty) glDrawElements(GL_TRIANGLE_STRIP, range.count, GL_UNSIGNED_SHORT, strip + range.first);
            }
            std::vector<uint8_t> pixels(kW*kH*4);
            if (msaa) {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved);
                glBlitFramebuffer(0,0,kW,kH, 0,0,kW,kH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                glBindFramebuffer(GL_FRAMEBUFFER, resolved);
            }
            glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            Require(glGetError() == GL_NO_ERROR, "mesh readback");
            return pixels;
        };
        const auto ref = render(0);
        Require(MaxDelta(ref, render(1)) == 0, "joined mesh preserves winding and coverage");
        Require(MaxDelta(ref, render(2)) == 0, "alpha-zero trim unchanged");
        Require(MaxDelta(ref, render(3)) > 0, "omitting the mesh changes pixels");
    }
    glDisable(GL_BLEND);
    if (msaa) {
        glDeleteFramebuffers(1, &msTarget);
        glDeleteRenderbuffers(1, &msColor);
    }
    std::printf("ocean grid: %d samples, 12 moving frames, joined and trimmed RGBA matched, 12 negative controls detected\n", std::max(1, samples));
    glDeleteProgram(prog);
}

static void ScalarTailCheck(const vgx::FsKey& k) {
    using namespace vgx;
    const long fastMode = FsAtFastMode();
    FsKey tail = k, general;
    tail.setWaterDiagonal(true, true, true);
    ShaderSource control, compact;
    FsAtFastModeForTest(0);
    GenerateFragmentShader(tail, compact);
    Require(compact.scalarSampling == 3, "no fast threshold: keep existing scalar shader");
    FsAtFastModeForTest(1);
    g_waterPipeTest = false;
    GenerateFragmentShader(k, control);
    g_waterPipeTest = true;
    GenerateFragmentShader(tail, compact);
    Require(compact.scalarSampling == 5 && compact.text.find("float maskAlpha") < compact.text.find("waterCapture") &&
            compact.text.find("float wave1") < compact.text.find("waterCapture") &&
            compact.text.find("float light = wave") != std::string::npos, "scalar compare and early independent samples");
    Require(keys27::ExactGeneral(tail, general) && !general.waterDiagonal() && !general.waterScalarTail() &&
            keys27::Shape(k) == keys27::Shape(tail) && control.texMask == compact.texMask &&
            control.nTev == compact.nTev && control.nTevCanon == compact.nTevCanon &&
            !std::memcmp(control.tevSrc,compact.tevSrc,sizeof compact.tevSrc), "general fallback interface");
    // GXV_WATER_TAIL=2: the same shader with mix(0, b, c) written b * c, twice; nothing else in the text or the interface.
    FsKey folded = k;
    folded.setWaterDiagonal(true, true, true, true);
    ShaderSource foldedSrc;
    GenerateFragmentShader(folded, foldedSrc);
    Require(folded.waterScalarTail() && folded.waterTailFold() && !tail.waterTailFold() && foldedSrc.scalarSampling == 5 &&
            foldedSrc.text != compact.text && foldedSrc.text.size() < compact.text.size() &&
            compact.text.find("mix(vec3(0.0), waterCapture.rgb") != std::string::npos && foldedSrc.text.find("mix(vec3(0.0), waterCapture.rgb") == std::string::npos &&
            foldedSrc.text.find("prev_a = v_col0.a * maskAlpha;") != std::string::npos &&
            foldedSrc.text.find("waterCapture.rgb * u_tev[") != std::string::npos &&
            foldedSrc.texMask == compact.texMask && foldedSrc.nTev == compact.nTev && foldedSrc.nTevCanon == compact.nTevCanon &&
            !std::memcmp(foldedSrc.tevSrc, compact.tevSrc, sizeof compact.tevSrc), "folded tail: two products, the same interface");
    {
        FsKey g2;
        Require(keys27::ExactGeneral(folded, g2) && !g2.waterDiagonal() && keys27::Shape(k) == keys27::Shape(folded), "folded tail: general fallback");
    }
    if (std::getenv("WATER_DUMP")) std::printf("---- tail\n%s\n---- folded\n%s\n", compact.text.c_str(), foldedSrc.text.c_str());
    auto bad = tail;
    bad.stage[2].rasSwap ^= 0x40;
    ShaderSource rejected;
    GenerateFragmentShader(bad, rejected);
    Require(!rejected.scalarSampling, "changed raster channel refused");
    unsigned colorControls = 0, rejectedPixels = 0, admittedPixels = 0;
    for (unsigned j = 0; j < 48; ++j) {
        float data[128]{};
        const auto n = BuildDistinctCanonicalTev(k,false,data,j);
        constexpr int adds[] = {0,40,120,255};
        const int add = adds[j%4];
        int rgb[4] = {add,add,add,int((j*7)%42)};
        constexpr int tint[4] = {200,230,210,255};
        Require(water::NeutralAdd(rgb,tint), "neutral uniform accepted");
        data[4] = data[5] = data[6] = rgb[0]/255.f;
        data[7] = rgb[3]/255.f;
        data[8] = 200.f/255.f; data[9] = 230.f/255.f; data[10] = 210.f/255.f;
        data[32] = float(j%7)*24.f; data[33] = float(j%9)*19.f;
        AtFastValues(k.alphaTest,data[32],data[33],data+36);
        data[44] = data[49] = std::ldexp(102.f/1024.f, int(j%5)-2);
        data[45] = data[46] = data[48] = data[50] = 0;
        IndPreValues(k,data+44,j&1 ? 896 : 960,j&1 ? 512 : 544,data+108);
        const auto ref = RenderVariant(k,control,data,n,false);
        const auto opt = RenderVariant(tail,compact,data,n,false);
        Require(!MaxDelta(ref,opt), "exact R8 compare, threshold, capture and mask");
        Require(!MaxDelta(ref,RenderVariant(folded,foldedSrc,data,n,false)), "GXV_WATER_TAIL=2: the zero mixes as products");
        for (size_t i = 3; i < ref.size(); i += 4) {
            if (ref[i]) ++admittedPixels; else ++rejectedPixels;
        }
        rgb[1] ^= 255;
        Require(!water::NeutralAdd(rgb,tint), "non-neutral replacement rejected");
        data[5] = rgb[1]/255.f;
        colorControls += MaxDelta(RenderVariant(k,control,data,n,false),RenderVariant(tail,compact,data,n,false)) != 0;
    }
    Require(colorControls && rejectedPixels && admittedPixels, "compare hits and both alpha outcomes exercised");
    FsAtFastModeForTest(fastMode);
    std::printf("scalar tail: 48 exact RGBA pairs (and 48 with the folded mixes), %u color controls changed pixels; alpha kept %u rejected %u\n",
                colorControls,admittedPixels,rejectedPixels);
}

static void IntensityCheck(const vgx::FsKey& k, const vgx::ShaderSource& before, const GLuint* textures) {
    using namespace vgx;
    Require(water::ScalarShape(k), "production water TEV selectors");
    for (unsigned i = 0; i < 4; ++i) {
        auto bad = k;
        bad.stage[i].lodBias = 1;
        Require(!water::ScalarShape(bad), "no biased reads");
        bad = k; bad.stage[i].texMap ^= 1;
        Require(!water::ScalarShape(bad), "map identity");
        for (unsigned bit = 0; bit < 24; ++bit) {
            bad = k; bad.stage[i].color ^= 1u << bit;
            Require(!water::ScalarShape(bad), "unexpected RGB operation");
            bad = k; bad.stage[i].alpha ^= 1u << bit;
            Require(!water::ScalarShape(bad), "unexpected alpha operation");
        }
    }
    FsKey special = k;
    special.setWaterDiagonal(true, true);
    FsKey general;
    Require(keys27::ExactGeneral(special, general) && !general.waterIntensity() &&
            keys27::Shape(special) == keys27::Shape(k), "scalar key fallback");
    ShaderSource fast;
    GenerateFragmentShader(special, fast);
    Require(fast.text.find("float wave0") != std::string::npos &&
            fast.text.find("float io = iv *") != std::string::npos, "both intensity paths emitted");
    Require(before.nTev == fast.nTev && !std::memcmp(before.tevSrc, fast.tevSrc, sizeof(fast.tevSrc)), "same uniform layout");
    if (std::getenv("WATER_PRINT")) std::puts(fast.text.c_str());
    GLuint intensity[2];
    glGenTextures(2, intensity);
    for (unsigned i = 0; i < 2; ++i) {
        glActiveTexture(GL_TEXTURE0 + i * 2);
        glBindTexture(GL_TEXTURE_2D, intensity[i]);
        const unsigned n = i ? 64 : 128;
        std::vector<uint8_t> data(4*n*n);
        for (unsigned j = 0; j < n*n; ++j)
            std::memset(&data[j*4], (j*37 + 13*(j/n) + 29*i) & 255, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    glActiveTexture(GL_TEXTURE7);
    unsigned sensitive[2]{};
    for (unsigned j = 0; j < 32; ++j) {
        float data[128]{};
        const size_t n = BuildDistinctCanonicalTev(k, false, data, j);
        data[4] = data[5] = data[6] = 40.f/255.f;
        data[7] = (j % 4 ? 20.f : float(j)) / 255.f;
        data[8] = 200.f/255.f; data[9] = 230.f/255.f; data[10] = 210.f/255.f;
        data[32] = data[33] = 0.f;
        data[36] = 0.5f/255.f;
        data[44] = data[49] = std::ldexp(102.f/1024.f, int(j%5)-2);
        data[45] = data[46] = data[48] = data[50] = 0.f;
        IndPreValues(k, data+44, j&1 ? 896 : 960, j&1 ? 512 : 544, data+108);
        const auto reference = RenderVariant(k, before, data, n, false);
        Require(MaxDelta(reference, RenderVariant(special, fast, data, n, false)) == 0, "scalar filtered samples and mask");
        for (unsigned i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + 2*i);
            glBindTexture(GL_TEXTURE_2D, textures[2*i]);
            const auto wrong = RenderVariant(special, fast, data, n, false);
            sensitive[i] += MaxDelta(wrong, RenderVariant(k, before, data, n, false)) != 0;
            glBindTexture(GL_TEXTURE_2D, intensity[i]);
        }
        glActiveTexture(GL_TEXTURE7);
        if (!j) { MeshCheck(special, fast, data, n, false); MeshCheck(special, fast, data, n, true); }
    }
    Require(sensitive[0] && sensitive[1], "independent color replacement negative controls");
    ScalarTailCheck(k);
    for (unsigned i = 0; i < 2; ++i) {
        glActiveTexture(GL_TEXTURE0 + i*2);
        glBindTexture(GL_TEXTURE_2D, textures[i*2]);
    }
    glActiveTexture(GL_TEXTURE7);
    glDeleteTextures(2,intensity);
    std::printf("intensity: 32 image pairs identical, %u/%u colored wave/offset controls changed pixels\n", sensitive[0], sensitive[1]);
}

int main() {
    Require(vgx::host::CreateContext(), "host GLES context");
    GLuint target = 0, fbo = 0, tex[8] = {};
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "RGBA framebuffer");
    glViewport(0, 0, kW, kH);
    glDisable(GL_DITHER);
    CreateMipTextures(tex);
    vgx::FsRegsModeForTest(1);
    unsigned cases = 0, diagonal = 0, sensitive = 0;
    uint32_t bp[9]{};
    bp[6] = 102u | (1u << 22);
    bp[7] = 102u << 11;
    bp[8] = 1u << 22;
    for (unsigned c = 0; c < 3; ++c) {
        for (unsigned bit = 0; bit < 24; ++bit) {
            bp[6 + c] ^= 1u << bit;
            Require(vgx::water::EqualPositiveDiagonal(bp[6], bp[7], bp[8]) == (bit >= 22),
                    "off-axis or unequal coefficients rejected, shared scale exponent ignored");
            bp[6 + c] ^= 1u << bit;
        }
    }
    Require(!vgx::water::EqualPositiveDiagonal(0, 0, 0), "reject zero");
    Require(!vgx::water::EqualPositiveDiagonal(0x7ff, 0x7ffu << 11, 0), "reject negative");
    for (unsigned flags = 0; flags < 64; ++flags) {
        vgx::FsKey k;
        k.numStages = 4; k.numTexGens = 5; k.texProjMask = 8;
        k.numIndStages = 1; k.ind[0].texMap = 2; k.ind[0].texCoord = 2;
        k.alphaTestOn = 1; k.alphaTest = 4 | (4 << 3) | (1 << 6);
        for (auto& s : k.stage) s.rasChan = 7;
        const int maps[] = {0, 0, 3, 1}, tc[] = {0, 1, 4, 3};
        for (int i = 0; i < 4; ++i) {
            k.stage[i].texEnable = 1;
            k.stage[i].texMap = maps[i];
            k.stage[i].texCoord = tc[i];
        }
        // PackC/PackA take D,C,B,A in increasing BP bit positions.
        k.stage[0].color = PackC(15,15,15,8,0,0,0,0,0);
        k.stage[0].alpha = PackA(7,7,7,4,0,0,0,0,0);
        k.stage[1].color = PackC(15,0,8,15,0,0,0,3,0);
        k.stage[1].alpha = PackA(7,0,4,7,0,0,0,1,0);
        k.stage[2].rasChan = 0;
        k.stage[2].color = PackC(0,2,3,0,3,1,0,0,0);
        k.stage[2].alpha = PackA(7,4,5,7,0,0,0,0,0);
        k.stage[3].color = PackC(0,4,8,15,0,0,1,0,0);
        k.stage[3].alpha = PackA(7,7,7,0,0,0,0,0,0);
        k.stage[3].ind = 0x270;
        if (flags & 1) k.setIndPre(4);
        if (flags & 2) k.stage[3].lodBias = 1;
        if (flags & 4) k.setTexVec2(1);
        if (flags & 8) k.setRejectZero(1);
        if (flags == 13) k.ind[0].pad[0] = 1; // production scaled indirect UV
        if (flags & 16) k.stage[2].alpha = PackA(7,4,5,0,0,0,0,0,0); // PREV.a is live
        if (flags & 32) k.stage[3].ind |= 1u << 20; // carry dependency, must not specialise
        const bool sparse = vgx::water::CanSpecialize(k, bp);
        Require(sparse == ((flags & 41u) == 9u), "only independent precomputed reject-zero keys");
        vgx::FsKey specialized = k;
        vgx::ShaderSource fast;
        vgx::ShaderSource before, after;
        vgx::g_waterPipeTest = false;
        vgx::GenerateFragmentShader(k, before);
        vgx::g_waterPipeTest = true;
        vgx::GenerateFragmentShader(k, after);
        if (sparse) {
            specialized.setWaterDiagonal(true);
            vgx::GenerateFragmentShader(specialized, fast);
            if (flags == 13) IntensityCheck(k, before, tex);
            Require(fast.text.find("io = iv.xy *") != std::string::npos, "diagonal water shader emitted");
            Require(fast.nTev == after.nTev && !std::memcmp(fast.tevSrc, after.tevSrc, sizeof(fast.tevSrc)),
                    "uniform layout compatible with general fallback");
            vgx::FsKey general;
            Require(vgx::keys27::ExactGeneral(specialized, general) && !general.waterDiagonal(), "general shader unrestricted");
            ++diagonal;
        }
        Require(before.tevGather && after.tevGather && before.nTev == after.nTev &&
                !std::memcmp(before.tevSrc, after.tevSrc, sizeof(before.tevSrc)), "uniform gather unchanged");
        const bool scheduled = after.text.find("waterCapture") != std::string::npos;
        if (flags & 32) Require(before.text == after.text, "carry path unchanged");
        if (scheduled) {
            ++cases;
            Require(after.text.find("vec3 ind0") < after.text.find("// stage 0"), "offset issued before wave");
            Require(after.text.find("waterCapture") < after.text.find("// stage 2"), "capture issued before foam");
            const auto alpha = after.text.find("prev_a = ra;");
            Require((alpha < after.text.find("// stage 2")) == bool(flags & 16), "only dead alpha writes elided");
        }
        for (unsigned j = 0; j < 4; ++j) {
            float data[128] = {};
            const size_t n = BuildDistinctCanonicalTev(k, false, data, 19 + j * 101 + flags);
            const auto a = RenderVariant(k, before, data, n, false);
            const auto b = RenderVariant(k, after, data, n, false);
            Require(MaxDelta(a, b) == 0, "identical captured RGBA");
            if (sparse) {
                // Wrong cross terms must be visible to the test, not just
                // rejected by the selector.
                const auto invalid = RenderVariant(specialized, fast, data, n, false);
                sensitive += MaxDelta(a, invalid) != 0;
                data[44] = data[49] = std::ldexp(102.f/1024.f, static_cast<int>(j)-1);
                data[45] = data[46] = data[48] = data[50] = 0.f;
                vgx::IndPreValues(k, data + 44, 960, 544, data + 108);
                const auto ref = RenderVariant(k, before, data, n, false);
                const auto opt = RenderVariant(specialized, fast, data, n, false);
                Require(MaxDelta(ref, opt) == 0, "diagonal capture matches full matrix including filtering");
                if (flags == 9 && j == 0) {
                    MeshCheck(specialized, fast, data, n, false);
                    MeshCheck(specialized, fast, data, n, true);
                }
            }
        }
    }
    Require(cases >= 16, "specialisation exercised");
    Require(diagonal == 8 && sensitive > 0, "both diagonal and wrong-matrix controls exercised");
    std::printf("diagonal: %u image pairs identical, %u wrong-matrix controls changed pixels\n", 4 * diagonal, sensitive);
    std::printf("PASS: %u water variants scheduled, 256 image pairs, max RGBA delta 0\n", cases);
}
