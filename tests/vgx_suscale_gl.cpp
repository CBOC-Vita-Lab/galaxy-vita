// GXV_FIX_SUSCALE: an indirect lookup that shares its coordinate with a colour texture of another size. The registers are written as the game writes them
// (BP words), the uniform block is made by the real BuildTevC (inline, or through the front-end split's finishing thread's reader: the caller sets GXV_SPLIT),
// the shader is the real generated one on Mesa, and every pixel is compared with GX's integer path (texels = uv x SU size; lookup = texels >> scale;
// offset = matrix x (value - 128); sample = texels + offset). Usage: vgx_suscale_gl <expect 0|1>: 1 = the pictures must equal GX's, 0 = (switch off) they must not.
#include "../platform/vgx/src/vgx_draw.cpp"
#include "../platform/vgx/src/vgx_stats.cpp"
#include <GLES2/gl2.h>
#include <chrono>
#include <cstdarg>
namespace vgx::host { bool CreateContext(); }
extern "C" int64_t port_host_time_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int64_t port_thread_cpu_us() { return 0; }
extern "C" void port_log(const char* f, ...) { va_list a; va_start(a, f); std::vfprintf(stderr, f, a); va_end(a); }
extern "C" void port_log_summary(const char* f, ...) { va_list a; va_start(a, f); std::vprintf(f, a); std::printf("\n"); va_end(a); }
namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}
using namespace vgx;
namespace {
constexpr int kN = 64; // the picture
void Require(bool ok, const char* why) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); } }
void BP(unsigned reg, unsigned v) { WriteBP(reg << 24 | v); }
uint8_t IndValue(int x, int y, int c) { return static_cast<uint8_t>(128 + (c ? ((x * 5 + y * 3) % 17) - 8 : ((x * 3 + y * 7) % 13) - 6)); }
GLuint Compile(GLenum t, const std::string& s) {
    GLuint o = glCreateShader(t); const char* p = s.c_str(); glShaderSource(o, 1, &p, nullptr); glCompileShader(o);
    GLint ok = 0; glGetShaderiv(o, GL_COMPILE_STATUS, &ok);
    if (!ok) { char l[2048]; glGetShaderInfoLog(o, sizeof l, nullptr, l); std::fprintf(stderr, "%s\n%s\n", l, p); }
    Require(ok, "compile"); return o;
}
void Texture(int unit, int w, int h, const std::vector<uint8_t>& px) {
    GLuint t; glGenTextures(1, &t); glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (GLenum e : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, e, GL_NEAREST);
    for (GLenum e : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, e, GL_REPEAT);
}
// base (map 0, coordinate 0) bw x bh, warped texture (map 1, coordinate 1) 64 x 64, indirect map (map 2, coordinate 0) iw x ih, lookup scale 2^-shift,
// the coordinate's register: su 0 the base's size (J3D's differed list, GX's own order), 1 the indirect map's (J3D's whole list), 2 a stale size.
unsigned Case(int bw, int bh, int iw, int ih, int shift, int su) {
    ResetState();
    BP(0x00, 2u | (1u << 10) | (1u << 16));                                             // 2 texgens, 2 stages, 1 indirect stage
    BP(0x28, (0u | (0u << 3) | (1u << 6) | (7u << 7)) | ((1u | (1u << 3) | (1u << 6) | (7u << 7)) << 12)); // m0 c0, m1 c1
    BP(0x27, 2u | (0u << 3));                                                          // the lookup: m2 c0
    BP(0xF6, 4); BP(0xF7, 14);                                                           // swap table 0: r g b a
    BP(0x25, static_cast<unsigned>(shift | shift << 4));
    // matrix 0 = identity: offsets (A, B) - 128 in texels: 512 / 1024 x 2^(18 - 17)
    BP(0x06, 512u | (0u << 11) | (2u << 22)); BP(0x07, 0u | (512u << 11) | (0u << 22)); BP(0x08, 0u | (0u << 11) | (1u << 22));
    BP(0x11, (7u << 4) | (1u << 9));                                                    // stage 1: bias STU, matrix 0
    BP(0xC0, (15u << 12) | (15u << 8) | (15u << 4) | 8u | (1u << 19));                 // stage 0: the base (then overwritten: only its order matters)
    BP(0xC2, (15u << 12) | (15u << 8) | (15u << 4) | 8u | (1u << 19));                 // stage 1: the warped texture
    const int cw = su == 0 ? bw : su == 1 ? iw : 8, ch = su == 0 ? bh : su == 1 ? ih : 8;
    BP(0xFE, 0x03FFFF); BP(0x30, static_cast<unsigned>(cw - 1) | 1u << 16);
    BP(0xFE, 0x03FFFF); BP(0x31, static_cast<unsigned>(ch - 1) | 1u << 16);
    BP(0x32, 63); BP(0x33, 63);
    FsKey fs;
    BuildFsKey(fs);
    Require(fs.numIndStages == 1 && fs.stage[1].ind && fs.stage[0].texEnable, "the key has the lookup");
    const uint16_t tw[8] = {static_cast<uint16_t>(bw), 64, static_cast<uint16_t>(iw)}, th[8] = {static_cast<uint16_t>(bh), 64, static_cast<uint16_t>(ih)};
    UniArena uni;
    uint32_t off[UB_COUNT], len[UB_COUNT] = {};
    for (auto& o : off) o = kNoBlock;
    split::BlockCtx ctx{&uni, off, len, true, false, 1};
    split::BuildTevC(ctx, g, fs, tw, th, false);
    ShaderSource src;
    GenerateFragmentShader(fs, src);
    const std::string vs = "attribute vec2 a_pos; varying vec3 v_tex0, v_tex1;\nvoid main(){gl_Position=vec4(a_pos,0.0,1.0);\n"
                           "v_tex0=vec3((a_pos*0.5+0.5)*0.9+0.0131,1.0);v_tex1=vec3((a_pos*0.5+0.5)*0.4+0.2003,1.0);}\n";
    GLuint p = glCreateProgram(), a = Compile(GL_VERTEX_SHADER, vs), b = Compile(GL_FRAGMENT_SHADER, src.text);
    glAttachShader(p, a); glAttachShader(p, b); glBindAttribLocation(p, 0, "a_pos"); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok); Require(ok, "link");
    glUseProgram(p);
    std::vector<uint8_t> base(bw * bh * 4, 77), warped(64 * 64 * 4), ind(iw * ih * 4);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) { uint8_t* q = &warped[(y * 64 + x) * 4]; q[0] = static_cast<uint8_t>(x * 4); q[1] = static_cast<uint8_t>(y * 4); q[2] = 9; q[3] = 255; }
    for (int y = 0; y < ih; ++y) for (int x = 0; x < iw; ++x) { uint8_t* q = &ind[(y * iw + x) * 4]; q[3] = IndValue(x, y, 0); q[2] = IndValue(x, y, 1); q[1] = q[0] = 128; }
    Texture(0, bw, bh, base); Texture(1, 64, 64, warped); Texture(2, iw, ih, ind);
    for (int m = 0; m < 3; ++m) { const GLint l = glGetUniformLocation(p, ("u_tex" + std::to_string(m)).c_str()); if (l >= 0) glUniform1i(l, m); }
    std::vector<float> tev(uni.data() + off[UB_TEV], uni.data() + off[UB_TEV] + len[UB_TEV]);
    if (src.tevGather) // (GXV_FS_REGS: the shader's u_tev has only the rows it reads)
        for (unsigned r = 0; r < src.nTev; ++r) std::copy_n(uni.data() + off[UB_TEV] + src.tevSrc[r] * 4, 4, tev.data() + r * 4);
    glUniform4fv(glGetUniformLocation(p, "u_tev"), src.nTev, tev.data());
    const float tri[] = {-1, -1, 3, -1, -1, 3};
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    std::vector<uint8_t> px(kN * kN * 4);
    glReadPixels(0, 0, kN, kN, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glDeleteProgram(p); glDeleteShader(a); glDeleteShader(b);
    unsigned bad = 0;
    for (int y = 0; y < kN; ++y)
        for (int x = 0; x < kN; ++x) {
            const double fx = (x + 0.5) / kN, fy = (y + 0.5) / kN;
            const double t0x = (fx * 0.9 + 0.0131) * cw / (1 << shift), t0y = (fy * 0.9 + 0.0131) * ch / (1 << shift);
            const int ix = static_cast<int>(std::floor(t0x)) % iw, iy = static_cast<int>(std::floor(t0y)) % ih;
            const double t1x = (fx * 0.4 + 0.2003) * 64 + IndValue(ix, iy, 0) - 128, t1y = (fy * 0.4 + 0.2003) * 64 + IndValue(ix, iy, 1) - 128;
            const int sx = static_cast<int>(std::floor(t1x)) & 63, sy = static_cast<int>(std::floor(t1y)) & 63;
            const uint8_t* q = &px[(y * kN + x) * 4];
            // (one texel of float rounding at a texel border is allowed: a border, not a wrong lookup)
            if (std::abs(q[0] - sx * 4) > 4 || std::abs(q[1] - sy * 4) > 4) ++bad;
        }
    return bad;
}
} // namespace
int main(int argc, char** argv) {
    const bool expect = argc > 1 && std::atoi(argv[1]) != 0;
    Require(host::CreateContext(), "GLES context");
    GLuint fbo, t; glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kN, kN, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    glViewport(0, 0, kN, kN); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_DITHER);
    int fails = 0;
    struct { int bw, bh, iw, ih, sh, su; bool differs; } c[] = {
        {128, 128, 128, 128, 0, 0, false}, {128, 64, 128, 64, 1, 0, false}, {64, 64, 32, 32, 0, 1, false}, // sizes agree / the indirect map's own size: nothing to correct
        {128, 128, 32, 32, 0, 0, true}, {256, 128, 64, 64, 0, 0, true}, {128, 128, 32, 32, 2, 0, true}, {32, 32, 64, 64, 0, 0, true}, {64, 128, 32, 32, 1, 0, true}};
    for (const auto& k : c) {
        const unsigned bad = Case(k.bw, k.bh, k.iw, k.ih, k.sh, k.su);
        const bool want = !k.differs || expect;
        const bool ok = want ? bad <= kN * kN / 200 : bad > kN * kN / 4; // (0.5 %: borders)
        std::printf("%-4s base %3dx%-3d map %3dx%-3d scale 1/%d, coordinate = %s: %4u of %d pixels not GX's\n", ok ? "ok" : "FAIL", k.bw, k.bh, k.iw, k.ih, 1 << k.sh,
                    k.su ? "indirect map's size" : "base's size", bad, kN * kN);
        fails += !ok;
    }
    { // a register no texture of the draw matches is not believed
        ResetState();
        float su[2]; FsKey fs; fs.numTexGens = 1; fs.numStages = 1; fs.numIndStages = 1; fs.stage[0].texEnable = 1; fs.ind[0].texMap = 2;
        uint32_t bp[256] = {}; const uint16_t w[8] = {128, 0, 32}; bp[0x30] = bp[0x31] = 7;
        if (fixes::IndSuScale(fs, bp, w, w, 0, su) || su[0] != 1.0f || su[1] != 1.0f) { std::printf("FAIL stale register\n"); ++fails; }
    }
    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
