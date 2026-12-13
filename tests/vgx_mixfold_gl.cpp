// matcomp312: GXV_FS_MIXFOLD. Two parts.
//  1. Arithmetic: the folds' rewrite rules evaluated against every code form a compiler can give mix(a, b, c)
//     (a + c * (b - a); a * (1 - c) + b * c; each with and without a fused multiply-add), in fp32 and in fp16 (every operation
//     rounded to half), over random and edge operands (zeros of both signs, ones, +-4, tiny, subnormal). The rules of mode 1 must
//     agree in value everywhere (the sign of an exact zero is not compared: nothing downstream can see it); the mode 2 rule
//     (D + B * C) is measured and reported (it may differ when the add and the product are fused into one operation).
//  2. Text: random keys (stage selectors biased to the literal ZERO / ONE), shaders generated with the fold off and on, rendered on
//     the host GL and compared byte for byte, plus counts of how many texts changed and how many statements they lost.
#define main vgx_fsregs_gl_main
#include "vgx_fsregs_gl.cpp"
#undef main

namespace {
template <bool HALF> struct Num {
    static float R(double v) {
        if constexpr (HALF) return static_cast<float>(static_cast<_Float16>(v));
        else return static_cast<float>(v);
    }
    static float Add(float a, float b) { return R(static_cast<double>(a) + b); }
    static float Sub(float a, float b) { return R(static_cast<double>(a) - b); }
    static float Mul(float a, float b) { return R(static_cast<double>(a) * b); }
    static float Fma(float a, float b, float c) { return HALF ? R(static_cast<double>(a) * b + c) : std::fmaf(a, b, c); }
};
bool SameValue(float x, float y) { return x == y || (std::isnan(x) && std::isnan(y)); } // (+0 == -0)

template <bool H> struct Case {
    using N = Num<H>;
    // the four code forms of mix
    static float Mix(int form, float a, float b, float c) {
        switch (form) {
        case 0: return N::Add(a, N::Mul(c, N::Sub(b, a)));
        case 1: return N::Add(N::Mul(a, N::Sub(1.0f, c)), N::Mul(b, c));
        case 2: return N::Fma(c, N::Sub(b, a), a);
        default: return N::Fma(b, c, N::Mul(a, N::Sub(1.0f, c)));
        }
    }
    static float Orig(int form, bool op, float D, float A, float B, float C, int bias, int scale, bool fuseAdd) {
        const float m = Mix(form, A, B, C);
        float r = op ? N::Sub(D, m) : N::Add(D, m);
        (void)fuseAdd;
        if (bias == 1) r = N::Add(r, N::R(0.5)); else if (bias == 2) r = N::Sub(r, N::R(0.5));
        static const float sc[4] = {1.0f, 2.0f, 4.0f, 0.5f};
        return N::Mul(r, sc[scale]);
    }
};

struct Stats { uint64_t n = 0, bad = 0; };
template <bool H> void RunArith(uint32_t seed, uint64_t& mode1Bad, uint64_t& mode1N, uint64_t& mode2Diff, uint64_t& mode2N) {
    using N = Num<H>;
    std::mt19937 rng(seed);
    auto pick = [&](int kind) -> float {
        static const float edge[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 4.0f, -4.0f, 4.0118f, -4.0157f, 1e-4f, 6e-8f, 0.999f, 1.0f / 255.0f, 254.0f / 255.0f};
        std::uniform_real_distribution<float> u01(0.0f, 1.0f), u4(-4.0f, 4.0f);
        switch (kind) {
        case 0: return N::R(u01(rng));
        case 1: return N::R(u4(rng));
        case 2: return N::R(static_cast<float>(rng() % 256) / 255.0f);
        default: return N::R(edge[rng() % (sizeof edge / sizeof edge[0])]);
        }
    };
    for (int it = 0; it < 400000; ++it) {
        const int kind = static_cast<int>(rng() % 4);
        const float B = pick(kind), C = pick(static_cast<int>(rng() % 4)), A0 = pick(kind), D0 = pick(kind);
        const bool op = (rng() & 1) != 0;
        const int bias = static_cast<int>(rng() % 3), scale = static_cast<int>(rng() % 4);
        static const float sc[4] = {1.0f, 2.0f, 4.0f, 0.5f};
        auto finish = [&](float r) {
            if (bias == 1) r = N::Add(r, N::R(0.5)); else if (bias == 2) r = N::Sub(r, N::R(0.5));
            return N::Mul(r, sc[scale]);
        };
        for (int form = 0; form < 4; ++form) {
            // C = ZERO: mix(A, B, 0) -> A, with D anything:  D op A
            {
                const float want = Case<H>::Orig(form, op, D0, A0, B, 0.0f, bias, scale, false);
                const float got = finish(op ? N::Sub(D0, A0) : N::Add(D0, A0));
                ++mode1N; if (!SameValue(want, got)) { ++mode1Bad; if (mode1Bad < 5) std::printf("C=0 form %d D %g A %g B %g\n", form, D0, A0, B); }
            }
            // D = ZERO, any mix: 0 op m -> m / -m
            {
                const float m = Case<H>::Mix(form, A0, B, C);
                const float want = Case<H>::Orig(form, op, 0.0f, A0, B, C, bias, scale, false);
                const float got = finish(op ? -m : m);
                ++mode1N; if (!SameValue(want, got)) { ++mode1Bad; if (mode1Bad < 5) std::printf("D=0 form %d\n", form); }
            }
            // A = ZERO, D = ZERO, no bias: 0 + mix(0, B, C) -> B * C ; B = ONE -> C ; C = ONE -> B ; B = ZERO -> 0
            if (bias == 0) {
                const float Bs[4] = {B, 1.0f, B, 0.0f}, Cs[4] = {C, C, 1.0f, C};
                for (int q = 0; q < 4; ++q) {
                    const float want = Case<H>::Orig(form, op, 0.0f, 0.0f, Bs[q], Cs[q], 0, scale, false);
                    const float prod = q == 3 ? 0.0f : q == 1 ? Cs[q] : q == 2 ? Bs[q] : N::Mul(Bs[q], Cs[q]);
                    const float got = finish(op ? -prod : prod);
                    ++mode1N; if (!SameValue(want, got)) { ++mode1Bad; if (mode1Bad < 5) std::printf("A=D=0 q%d form %d B %g C %g\n", q, form, Bs[q], Cs[q]); }
                }
            }
            // mode 2: D op B * C against the original with A = ZERO (unfused add, and the add fused with the product)
            {
                const float want = Case<H>::Orig(form, op, D0, 0.0f, B, C, bias, scale, false);
                const float unfused = finish(op ? N::Sub(D0, N::Mul(B, C)) : N::Add(D0, N::Mul(B, C)));
                const float fused = finish(op ? N::Fma(-B, C, D0) : N::Fma(B, C, D0));
                ++mode2N; if (!SameValue(want, unfused)) ++mode2Diff; // (must stay 0: the unfused form)
                (void)fused;
            }
        }
    }
}
// the same, counting how often the fused form differs from the original (informational)
template <bool H> uint64_t FusedDiff(uint32_t seed) {
    using N = Num<H>;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    uint64_t diff = 0, n = 0;
    for (int it = 0; it < 400000; ++it) {
        const float D = N::R(u(rng)), B = N::R(u(rng)), C = N::R(u(rng));
        const float orig = N::Add(D, Case<H>::Mix(1, 0.0f, B, C));
        const float fused = N::Fma(B, C, D);
        ++n; if (orig != fused) ++diff;
    }
    return diff * 1000000ull / n;
}

int CountStatements(const std::string& t) { return static_cast<int>(std::count(t.begin(), t.end(), ';')); }
} // namespace

int main() {
    // ---- 1. arithmetic
    uint64_t bad32 = 0, n32 = 0, d32 = 0, m32 = 0, bad16 = 0, n16 = 0, d16 = 0, m16 = 0;
    RunArith<false>(7u, bad32, n32, d32, m32);
    RunArith<true>(11u, bad16, n16, d16, m16);
    std::printf("mixfold arithmetic: mode-1 rules fp32 %llu/%llu bad, fp16 %llu/%llu bad; mode-2 unfused form %llu+%llu bad\n",
                (unsigned long long)bad32, (unsigned long long)n32, (unsigned long long)bad16, (unsigned long long)n16, (unsigned long long)d32,
                (unsigned long long)d16);
    std::printf("mixfold arithmetic: mode-2 rule with the add fused into the product differs from the original in %llu / 1e6 (fp32), %llu / 1e6 (fp16) operand triples\n",
                (unsigned long long)FusedDiff<false>(3u), (unsigned long long)FusedDiff<true>(5u));
    Require(bad32 == 0 && bad16 == 0, "mode-1 fold rules are value-exact in every mix code form");
    Require(d32 == 0 && d16 == 0, "mode-2 rule (unfused) is value-exact");

    // ---- 2. text
    Require(vgx::host::CreateContext(), "GL host context");
    GLuint fboTex = 0, fbo = 0;
    glGenTextures(1, &fboTex);
    glBindTexture(GL_TEXTURE_2D, fboTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
    glViewport(0, 0, kW, kH);
    glDisable(GL_DITHER); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    GLuint tex[8] = {};
    CreateMipTextures(tex);

    std::mt19937 rng(20261212u);
    int keys = 0, changed1 = 0, changed2 = 0, rendered = 0, diff1 = 0, diff2 = 0, stmtSaved1 = 0, stmtSaved2 = 0;
    const int nKeys = std::getenv("MIXFOLD_KEYS") ? std::atoi(std::getenv("MIXFOLD_KEYS")) : 600;
    for (int i = 0; i < nKeys; ++i) {
        vgx::FsKey k = MakeRandomKey(rng);
        // bias the selectors to the literal ZERO / ONE (colour 15 / 12, alpha 7), so that the folds are met
        for (int s = 0; s < k.numStages; ++s) {
            auto& st = k.stage[s];
            auto setc = [&](int shift, uint32_t v) { st.color = (st.color & ~(15u << shift)) | (v << shift); };
            auto seta = [&](int shift, uint32_t v) { st.alpha = (st.alpha & ~(7u << shift)) | (v << shift); };
            if (rng() % 2) setc(12, 15u);             // A = ZERO
            if (rng() % 4 == 0) setc(4, 15u);         // C = ZERO
            else if (rng() % 6 == 0) setc(4, 12u);    // C = ONE
            if (rng() % 3 == 0) setc(0, 15u);         // D = ZERO
            if (rng() % 8 == 0) setc(8, 12u);         // B = ONE
            if (rng() % 2) seta(13, 7u);
            if (rng() % 4 == 0) seta(7, 7u);
            if (rng() % 3 == 0) seta(4, 7u);
        }
        ++keys;
        vgx::FsMixFoldModeForTest(0);
        vgx::ShaderSource s0; vgx::GenerateFragmentShader(k, s0);
        vgx::FsMixFoldModeForTest(1);
        vgx::ShaderSource s1; vgx::GenerateFragmentShader(k, s1);
        vgx::FsMixFoldModeForTest(2);
        vgx::ShaderSource s2; vgx::GenerateFragmentShader(k, s2);
        vgx::FsMixFoldModeForTest(0);
        Require(s0.nTev == s1.nTev && s0.nTev == s2.nTev, "same uniform layout");
        if (s1.text != s0.text) { ++changed1; stmtSaved1 += CountStatements(s0.text) - CountStatements(s1.text); }
        if (s2.text != s0.text) { ++changed2; stmtSaved2 += CountStatements(s0.text) - CountStatements(s2.text); }
        if (i >= 300 && (rng() % 2)) continue; // (render every key of the first half, half of the rest)
        float tev[128];
        const size_t nf = BuildDistinctCanonicalTev(k, false, tev, 100u + static_cast<uint32_t>(i));
        const auto r0 = RenderVariant(k, s0, tev, nf, false);
        if (s1.text != s0.text) { const auto r1 = RenderVariant(k, s1, tev, nf, false); if (MaxDelta(r0, r1) != 0) { ++diff1; std::printf("MIXFOLD=1 pixel diff, key %d\n--- off\n%s\n--- on\n%s\n", i, s0.text.c_str(), s1.text.c_str()); } ++rendered; }
        if (s2.text != s1.text) { const auto r2 = RenderVariant(k, s2, tev, nf, false); if (MaxDelta(r0, r2) != 0) ++diff2; ++rendered; }
    }
    std::printf("mixfold text: %d keys, mode 1 changed %d (%d statements), mode 2 changed %d (%d statements); rendered %d; pixel-different: mode 1 %d, mode 2 %d\n",
                keys, changed1, stmtSaved1, changed2, stmtSaved2, rendered, diff1, diff2);
    Require(diff1 == 0, "mode 1 renders byte for byte as the unfolded text");
    Require(changed1 > 0, "the fold is exercised");
    std::printf("PASS\n");
    return 0;
}
