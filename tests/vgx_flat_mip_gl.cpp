// Host GLES readback: test spatial filtering and intensity storage separately.
#include <GLES3/gl3.h>
#define main fsregs_main
#include "vgx_fsregs_gl.cpp"
#undef main

namespace {
constexpr uint8_t levels[] = {0, 17, 170, 238, 255};
constexpr int side = 128;

GLuint MakeChain(bool flat, bool intensity = false) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    // Complete the GLES2 chain through 1x1 by extending the final grey.
    for (int l = 0, w = side; w && (!intensity || l < 5); ++l, w >>= 1) {
        std::vector<uint8_t> pixels(w * w * 4, levels[std::min(l, 4)]);
        if (!flat) {
            for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x)
                std::memset(pixels.data() + (y*w+x)*4, ((x+y)&1) ? 255 : 0, 4);
        }
        if (intensity) glTexImage2D(GL_TEXTURE_2D, l, GL_R8, w, w, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
        else glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA, w, w, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
    if (intensity) {
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,4);
        for (auto c : {GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B, GL_TEXTURE_SWIZZLE_A})
            glTexParameteri(GL_TEXTURE_2D,c,GL_RED);
    }
    Require(glGetError() == GL_NO_ERROR, "upload mip chain");
    return texture;
}
} // namespace

int main() {
    Require(vgx::host::CreateContext(), "host GLES context");
    GLuint target = 0, fbo = 0;
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "RGBA framebuffer");
    glViewport(0, 0, kW, kH);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    const GLuint program = Link(
        "attribute vec2 a_pos; void main() { gl_Position=vec4(a_pos,0.0,1.0); }",
        R"(
            precision highp float;
            uniform highp sampler2D u_tex;
            uniform vec4 u_params;
            void main() {
                vec2 p = gl_FragCoord.xy - vec2(31.5, 32.5);
                vec2 q = p + u_params.z * 5.0 * sin(p.yx * vec2(0.47, 0.37));
                vec2 uv = (q + u_params.w) * u_params.x / 128.0;
                gl_FragColor = texture2D(u_tex, uv, u_params.y);
            }
        )");
    glUseProgram(program);
    const GLint params = glGetUniformLocation(program, "u_params");
    Require(params >= 0, "sampling parameters present");
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(glGetUniformLocation(program, "u_tex"), 0);
    const float triangle[] = {-1,-1, 3,-1, -1,3};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, triangle);
    glEnableVertexAttribArray(0);
    const GLuint flat = MakeChain(true), checker = MakeChain(false);

    auto draw = [&](GLuint tex, GLenum min, GLenum mag, GLenum wrap, float scale, float bias, bool warp, float offset = 0.f) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag);
        glUniform4f(params, scale, bias, warp ? 1.f : 0.f, offset);
        glClearColor(1.f, 0.f, 1.f, 0.f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        std::vector<uint8_t> image(kW * kH * 4);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        Require(glGetError() == GL_NO_ERROR, "draw and RGBA readback");
        return image;
    };

    unsigned comparisons = 0, controls = 0, warpedRanges = 0;
    for (GLenum wrap : {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT}) {
        for (bool interpolate : {false, true}) {
            const GLenum before = interpolate ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST;
            const GLenum after = interpolate ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST;
            // Without a warp, dUV/dpixel = scale / 128, so the implicit LOD is
            // exactly 'level' before bias. Cross both integer and half-level seams.
            for (int level = -2; level <= 5; ++level) {
                const float scale = std::ldexp(1.f, level);
                for (bool warp : {false, true}) {
                    for (float bias : {-0.515625f,-0.5f,-0.484375f,-0.015625f,0.f,0.015625f,0.25f,0.484375f,0.5f,0.515625f}) {
                        const auto a = draw(flat, before, GL_LINEAR, wrap, scale, bias, warp);
                        const auto b = draw(flat, after, GL_NEAREST, wrap, scale, bias, warp);
                        const int delta = MaxDelta(a, b);
                        if (delta) {
                            std::fprintf(stderr, "FAIL: min %x -> %x wrap %x level %d bias %g warp %d: RGBA delta %d\n",
                                         before, after, wrap, level, bias, warp, delta);
                            return 1;
                        }
                        if (!warp && bias == 0.f) {
                            const uint8_t expected = levels[std::clamp(level, 0, 4)];
                            Require(std::all_of(a.begin(), a.end(), [=](uint8_t v){ return v == expected; }),
                                    "all channels sample the requested integral level");
                        }
                        if (warp && level == 1 && bias == 0.f) {
                            const auto range = std::minmax_element(a.begin(), a.end());
                            Require(*range.first < *range.second, "warped gradients select multiple mip values");
                            ++warpedRanges;
                        }
                        ++comparisons;
                    }
                }
            }
            const auto ref = draw(checker, before, GL_LINEAR, wrap, 2.f, 0.25f, false, 0.25f);
            Require(MaxDelta(ref, draw(checker, after, GL_LINEAR, wrap, 2.f, 0.25f, false, 0.25f)) > 32,
                    "non-flat texture detects a minification change");
            ++controls;
        }
        const auto mag = draw(checker, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, wrap, 0.25f, -0.25f, true);
        Require(MaxDelta(mag, draw(checker, GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST, wrap, 0.25f, -0.25f, true)) > 32,
                "non-flat texture detects a magnification change");
        const auto mixed = draw(flat, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, wrap, 2.f, 0.25f, false);
        const auto snapped = draw(flat, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, wrap, 2.f, 0.25f, false);
        Require(mixed[0] > levels[1] && mixed[0] < levels[2] && snapped[0] == levels[1],
                "dropping between-level interpolation changes even a flat chain");
        controls += 2;
    }
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (version && std::strstr(version,"OpenGL ES 3.")) {
        // GLES R8 + RRRR swizzle models the channel mapping, not native
        // GXM storage or its descriptor. Stop both chains at 8x8.
        glBindTexture(GL_TEXTURE_2D,flat);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,4);
        const GLuint compact = MakeChain(true,true);
        unsigned pairs = 0;
        for (auto wrap : {GL_REPEAT, GL_CLAMP_TO_EDGE})
            for (auto min : {GL_NEAREST_MIPMAP_LINEAR, GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_NEAREST}) {
                const auto mag = (min == GL_NEAREST_MIPMAP_LINEAR || min == GL_NEAREST_MIPMAP_NEAREST) ? GL_NEAREST : GL_LINEAR;
                for (float bias : {0.f, 0.5f, 3.1875f})
                    for (int level = -5; level <= 5; ++level)
                        for (bool warp : {false,true}) {
                            const float scale = std::ldexp(1.f,level);
                            const auto a = draw(flat,min,mag,wrap,scale,bias,warp);
                            const auto b = draw(compact,min,mag,wrap,scale,bias,warp);
                            Require(!MaxDelta(a,b), "R8 RRRR and authored RGBA8 filter identically");
                            ++pairs;
                        }
            }
        glBindTexture(GL_TEXTURE_2D,compact);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_A,GL_ONE);
        const auto wrong = draw(compact,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR,GL_REPEAT,1.f,0.f,false);
        Require(wrong[0] == 0 && wrong[3] == 255, "missing alpha swizzle is visible");
        glDeleteTextures(1,&compact);
        std::printf("PASS flat I8 GLES 3: %u exact RRRR vs RGBA8 pairs and alpha control\n", pairs);
    } else {
        std::puts("SKIP flat I8 GLES 3 swizzle readback: context unavailable");
    }
    glDeleteProgram(program);
    glDeleteFramebuffers(1, &fbo);
    const GLuint textures[] = {flat, checker, target};
    glDeleteTextures(3, textures);
    std::printf("PASS flat mips: %u RGBA pairs, max delta 0, %u spatial LOD sweeps, %u negative controls\n",
                comparisons, warpedRanges, controls);
}
