// shaderdiff (matcomp312): old text vs new text of every fragment key of a warm-up list (vgx_shaderlist.bin, as the game writes it and
// tools/pack24/listnames.cpp reads it), with and without a text switch of the generator, and what the new text saves.
//   shaderdiff --list <vgx_shaderlist.bin> [--mode N] [--used] [--dump DIR] [--top N]
//   shaderdiff --random N [--seed S] [--mode N] [--dump DIR] [--top N]       (no list at hand: a corpus biased to literal selectors)
// The switch compared is GXV_FS_MIXFOLD (FsMixFoldModeForTest(0) against FsMixFoldModeForTest(N), N defaults to 1). The rest of the
// generator runs under the environment the tool is started in: use tools/shaderdiff/run.sh, which sets the game's defaults.
// Per key it counts: statements (';' in the text), texture reads ('texture2D'), mix() calls, and characters; the totals, the number of keys
// whose text changed, and the top-N keys by statements saved. "--dump DIR" writes <hash>.old.txt / <hash>.new.txt for each changed key,
// ready for tools/audit_shacc_fragment.sh on the owner's machine (see tools/shaderdiff/README.txt).
#include "vgx_shadergen.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>
using namespace vgx;
extern "C" void port_log_summary(const char*, ...) {}
namespace vgx { bool LogEnabled() { return false; } }
struct Hdr { char magic[8]; uint32_t vs, fs, gen, res; };
struct Cnt { int stmts = 0, tex = 0, mixes = 0, chars = 0, ops = 0; }; // ops: + - * / and 3 per mix() (a rough ALU count)
static Cnt Count(const std::string& t) {
    Cnt c;
    for (char ch : t) c.stmts += ch == ';';
    for (size_t p = 0; (p = t.find("texture2D", p)) != std::string::npos; p += 9) ++c.tex;
    for (size_t p = 0; (p = t.find("mix(", p)) != std::string::npos; p += 4) ++c.mixes;
    for (char ch : t) c.ops += ch == '+' || ch == '*' || ch == '/' || ch == '-';
    c.ops += 2 * c.mixes; // (the '(' of mix(...) is no operator; a mix is about 3 more)
    c.chars = static_cast<int>(t.size());
    return c;
}
static uint32_t PackC(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t bias, uint32_t op, uint32_t clamp, uint32_t scale, uint32_t dst) {
    return (a & 15u) | ((b & 15u) << 4) | ((c & 15u) << 8) | ((d & 15u) << 12) | ((bias & 3u) << 16) | ((op & 1u) << 18) | ((clamp & 1u) << 19) | ((scale & 3u) << 20) | ((dst & 3u) << 22);
}
static uint32_t PackA(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t bias, uint32_t op, uint32_t clamp, uint32_t scale, uint32_t dst) {
    return ((a & 7u) << 4) | ((b & 7u) << 7) | ((c & 7u) << 10) | ((d & 7u) << 13) | ((bias & 3u) << 16) | ((op & 1u) << 18) | ((clamp & 1u) << 19) | ((scale & 3u) << 20) | ((dst & 3u) << 22);
}
static FsKey RandomKey(std::mt19937& rng) {
    auto R = [&](uint32_t n) { return rng() % n; };
    FsKey k;
    k.numStages = static_cast<uint8_t>(1 + R(4));
    k.numTexGens = static_cast<uint8_t>(1 + R(3));
    if (R(2) == 0) { k.alphaTestOn = 1; k.alphaTest = static_cast<uint8_t>(R(8) | (R(8) << 3) | (R(4) << 6)); }
    for (int s = 0; s < k.numStages; ++s) {
        auto& st = k.stage[s];
        st.texEnable = R(4) != 0; st.texMap = static_cast<uint8_t>(R(4)); st.texCoord = static_cast<uint8_t>(R(k.numTexGens));
        st.rasChan = static_cast<uint8_t>(R(4) == 0 ? 7 : 0);
        auto lit = [&](uint32_t n, uint32_t zero, uint32_t one) { const uint32_t r = R(8); return r == 0 ? zero : (r == 1 && one != 99 ? one : R(n)); };
        const uint32_t dst = s == k.numStages - 1 ? 0 : R(4);
        st.color = PackC(lit(16, 15, 12), lit(16, 15, 12), lit(16, 15, 12), lit(16, 15, 99), R(3) == 0 ? 1 : 0, R(5) == 0, 1, R(4) == 0 ? 1 : 0, dst);
        st.alpha = PackA(lit(8, 7, 99), lit(8, 7, 99), lit(8, 7, 99), lit(8, 7, 99), R(4) == 0, R(5) == 0, 1, R(4) == 0 ? 1 : 0, dst);
    }
    return k;
}
int main(int argc, char** argv) {
    const char* list = nullptr; const char* dump = nullptr; long mode = 1, nRandom = 0, top = 12; unsigned seed = 1; bool used = false;
    for (int i = 1; i < argc; ++i) {
        auto arg = [&](const char* n) { return !std::strcmp(argv[i], n) && i + 1 < argc; };
        if (arg("--list")) list = argv[++i];
        else if (arg("--mode")) mode = std::atol(argv[++i]);
        else if (arg("--dump")) dump = argv[++i];
        else if (arg("--top")) top = std::atol(argv[++i]);
        else if (arg("--random")) nRandom = std::atol(argv[++i]);
        else if (arg("--seed")) seed = static_cast<unsigned>(std::atol(argv[++i]));
        else if (!std::strcmp(argv[i], "--used")) used = true;
        else { std::fprintf(stderr, "usage: shaderdiff --list FILE | --random N [--mode N] [--used] [--dump DIR] [--top N] [--seed S]\n"); return 1; }
    }
    std::vector<FsKey> F;
    if (list) {
        FILE* f = std::fopen(list, "rb");
        if (!f) { std::perror(list); return 1; }
        Hdr h;
        if (std::fread(&h, sizeof h, 1, f) != 1 || std::memcmp(h.magic, "VGXSHL01", 8) != 0 || h.vs != sizeof(VsKey) || h.fs != sizeof(FsKey) || h.gen != kShaderGenVersion) {
            std::fprintf(stderr, "shaderdiff: %s is not a list of this generator\n", list);
            return 2;
        }
        std::set<uint32_t> usedF; std::vector<FsKey> all; uint32_t type;
        while (std::fread(&type, 4, 1, f) == 1) {
            if (type == 1) { VsKey k; if (std::fread(&k, sizeof k, 1, f) != 1) break; }
            else if (type == 2) { FsKey k; if (std::fread(&k, sizeof k, 1, f) != 1) break; all.push_back(k); }
            else if (type == 3) { uint32_t v[2]; if (std::fread(v, 8, 1, f) != 1) break; usedF.insert(v[1]); }
            else if (type == 4) { uint32_t v[4]; if (std::fread(v, 16, 1, f) != 1) break; usedF.insert(v[1]); }
            else break;
        }
        std::fclose(f);
        for (size_t i = 0; i < all.size(); ++i) if (!used || usedF.count(static_cast<uint32_t>(i))) F.push_back(all[i]);
    } else if (nRandom > 0) {
        std::mt19937 rng(seed);
        for (long i = 0; i < nRandom; ++i) F.push_back(RandomKey(rng));
    } else { std::fprintf(stderr, "shaderdiff: --list or --random needed\n"); return 1; }

    struct Row { unsigned long long hash; Cnt a, b; };
    std::vector<Row> rows;
    Cnt ta, tb; size_t changed = 0, same = 0;
    for (FsKey k : F) {
        CanonListFsKey(k);
        FsMixFoldModeForTest(0);
        ShaderSource s0; GenerateFragmentShader(k, s0);
        FsMixFoldModeForTest(mode);
        ShaderSource s1; GenerateFragmentShader(k, s1);
        FsMixFoldModeForTest(0);
        const Cnt a = Count(s0.text), b = Count(s1.text);
        ta.stmts += a.stmts; ta.tex += a.tex; ta.mixes += a.mixes; ta.chars += a.chars; ta.ops += a.ops;
        tb.stmts += b.stmts; tb.tex += b.tex; tb.mixes += b.mixes; tb.chars += b.chars; tb.ops += b.ops;
        const unsigned long long h = HashKey(&k, sizeof k);
        if (s0.text == s1.text) { ++same; continue; }
        ++changed;
        rows.push_back({h, a, b});
        if (dump) {
            char p[512];
            std::snprintf(p, sizeof p, "%s/%016llx.old.txt", dump, h); if (FILE* o = std::fopen(p, "w")) { std::fputs(s0.text.c_str(), o); std::fclose(o); }
            std::snprintf(p, sizeof p, "%s/%016llx.new.txt", dump, h); if (FILE* o = std::fopen(p, "w")) { std::fputs(s1.text.c_str(), o); std::fclose(o); }
        }
    }
    std::printf("keys %zu, text changed %zu, identical %zu (GXV_FS_MIXFOLD=%ld against 0)\n", F.size(), changed, same, mode);
    std::printf("            old        new      saved\n");
    std::printf("statements  %-10d %-10d %d (%.2f%%)\n", ta.stmts, tb.stmts, ta.stmts - tb.stmts, ta.stmts ? 100.0 * (ta.stmts - tb.stmts) / ta.stmts : 0.0);
    std::printf("tex reads   %-10d %-10d %d\n", ta.tex, tb.tex, ta.tex - tb.tex);
    std::printf("mix() calls %-10d %-10d %d\n", ta.mixes, tb.mixes, ta.mixes - tb.mixes);
    std::printf("est. ALU ops %-10d %-10d %d (%.2f%%)\n", ta.ops, tb.ops, ta.ops - tb.ops, ta.ops ? 100.0 * (ta.ops - tb.ops) / ta.ops : 0.0);
    std::printf("characters  %-10d %-10d %d\n", ta.chars, tb.chars, ta.chars - tb.chars);
    std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.a.ops - x.b.ops > y.a.ops - y.b.ops; });
    for (size_t i = 0; i < rows.size() && static_cast<long>(i) < top; ++i)
        std::printf("  key %016llx: ops %d -> %d, statements %d -> %d, mix %d -> %d, tex %d -> %d\n", rows[i].hash, rows[i].a.ops, rows[i].b.ops, rows[i].a.stmts, rows[i].b.stmts, rows[i].a.mixes, rows[i].b.mixes, rows[i].a.tex, rows[i].b.tex);
    return 0;
}
