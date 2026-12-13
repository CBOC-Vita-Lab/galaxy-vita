// GXV_HUDRETAIN host proof (hudretain, tools/test_hud_retain.sh): the real lyt_animation.cpp / lyt_pane.cpp / lyt_material.cpp animation
// path over random panes, materials and random animation resources (all four pane and material curve kinds, texture patterns, caps that
// gate the writes), random frames (held for several turns, running, exact key frames, NaN), and game writes into the animated fields
// between turns. After every turn every pane's and material's fields are hashed. The script runs this with GXV_HUDRETAIN=0, 1 and 2
// (the switch is read once per process) and requires the same hash; mode 2 must also log no mismatch ("differed" count 0 on the last line).
#include "nw4r/lyt/animation.h"
#include "nw4r/lyt/material.h"
#include "nw4r/lyt/layout.h"
#include "nw4r/lyt/pane.h"
#include "nw4r/lyt/resources.h"
#include <revolution/mem/allocator.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>
using namespace nw4r::lyt;

MEMAllocator* Layout::mspAllocator = nullptr;
namespace nw4r { namespace lyt { namespace detail { int gPortWarmPass = 0; } } }

static unsigned logLines = 0, badLines = 0, comparisons = 0;
extern "C" void port_log_summary(const char* f, ...) {
    logLines++;
    char b[512]; va_list a; va_start(a, f); __builtin_vsnprintf(b, sizeof b, f, a); va_end(a);
    if (strstr(b, "hudretain: link ")) badLines++;
    const char* verified = strstr(b, "verify: ");
    if (verified) comparisons = static_cast<unsigned>(strtoul(verified + 8, nullptr, 10));
    if (getenv("HR_LOG")) fprintf(stderr, "%s\n", b);
}
static size_t maxAllocation = ~size_t(0), lastBytes = 0;
static int refused = 0;
extern "C" void* MEMAllocFromAllocator(MEMAllocator*, u32 n) {
    if (n > maxAllocation) { ++refused; return nullptr; }
    lastBytes = n;
    return calloc(1, n);
}
extern "C" void MEMFreeToAllocator(MEMAllocator*, void* p) { free(p); }

static unsigned rs = 1;
static unsigned rnd() { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static float frand() { return (float)(int)(rnd() % 4001 - 2000) / 16.0f; }

struct TPane : Pane {
    u8 cols[16];
    TPane(const res::Pane* r) : Pane(r) { memset(cols, 0, sizeof cols); }
    void SetColorElement(u32 i, u8 v) override { cols[i & 15] = v; }
};

// ---- a random animation block, byte buffer with the offsets the real loader makes
struct Blk {
    std::vector<unsigned char> b;
    size_t put(const void* p, size_t n) { size_t at = b.size(); b.insert(b.end(), (const unsigned char*)p, (const unsigned char*)p + n); return at; }
    void pad4() { while (b.size() & 3) b.push_back(0); }
};
static const u32 kKinds[] = {res::ANIMATIONTYPE_RLPA, res::ANIMATIONTYPE_RLVI, res::ANIMATIONTYPE_RLVC, res::ANIMATIONTYPE_RLMC,
                             res::ANIMATIONTYPE_RLTS, res::ANIMATIONTYPE_RLTP, res::ANIMATIONTYPE_RLIM};
static std::vector<unsigned char> makeBlock(int nCont, bool paneConts, int* framesOut) {
    Blk B; res::AnimationBlock h; memset(&h, 0, sizeof h);
    h.frameSize = 40; h.loop = 1; h.animContNum = nCont; h.animContOffsetsOffset = sizeof h;
    B.put(&h, sizeof h);
    std::vector<u32> contOff(nCont);
    size_t offTab = B.put(contOff.data(), 4 * nCont);
    for (int c = 0; c < nCont; c++) {
        B.pad4();
        size_t contAt = B.b.size(); contOff[c] = contAt;
        res::AnimationContent ac; memset(&ac, 0, sizeof ac);
        int nInfo = 1 + rnd() % 3; ac.num = nInfo; ac.type = paneConts ? ANIMCONTENTTYPE_PANE : ANIMCONTENTTYPE_MATERIAL;
        B.put(&ac, sizeof ac);
        std::vector<u32> infoOff(nInfo);
        size_t infoTab = B.put(infoOff.data(), 4 * nInfo);
        for (int i = 0; i < nInfo; i++) {
            B.pad4();
            size_t infoAt = B.b.size(); infoOff[i] = infoAt - contAt;
            res::AnimationInfo ai; memset(&ai, 0, sizeof ai);
            u32 kind;
            if (paneConts) { static const int pk[] = {0, 1, 2}; kind = kKinds[pk[rnd() % 3]]; }
            else { static const int mk[] = {3, 4, 5, 6}; kind = kKinds[mk[rnd() % 4]]; }
            int nT = 1 + rnd() % 4; ai.kind = kind; ai.num = nT;
            B.put(&ai, sizeof ai);
            std::vector<u32> tOff(nT);
            size_t tTab = B.put(tOff.data(), 4 * nT);
            for (int t = 0; t < nT; t++) {
                B.pad4();
                size_t tAt = B.b.size(); tOff[t] = tAt - infoAt;
                res::AnimationTarget at; memset(&at, 0, sizeof at);
                at.id = rnd() % 4;
                at.target = (kind == res::ANIMATIONTYPE_RLPA) ? rnd() % 10 : (kind == res::ANIMATIONTYPE_RLVC) ? rnd() % 16 : (kind == res::ANIMATIONTYPE_RLMC) ? rnd() % 17 : rnd() % 5;
                int nk = (rnd() % 5 == 0) ? 1 : 1 + rnd() % 6;
                at.keyNum = nk; at.keysOffset = sizeof at;
                B.put(&at, sizeof at);
                float f = 0;
                for (int k = 0; k < nk; k++) {
                    f += (rnd() % 4 == 0) ? 0.0f : (float)(1 + rnd() % 8);  // (equal frames in a row: the hermite function's duplicate-key branch)
                    if (kind == res::ANIMATIONTYPE_RLVI || kind == res::ANIMATIONTYPE_RLTP) { res::StepKey sk; sk.frame = f; sk.value = rnd() % 3; sk.pad = 0; B.put(&sk, sizeof sk); }
                    else { res::HermiteKey hk; hk.frame = f; hk.value = frand(); hk.slope = frand() / 8; B.put(&hk, sizeof hk); }
                }
            }
            memcpy(&B.b[tTab], tOff.data(), 4 * nT);
        }
        memcpy(&B.b[infoTab], infoOff.data(), 4 * nInfo);
    }
    memcpy(&B.b[offTab], contOff.data(), 4 * nCont);
    *framesOut = 40;
    return B.b;
}

static unsigned long long H = 1469598103934665603ull;
static void hb(const void* p, size_t n) { const unsigned char* b = (const unsigned char*)p; for (size_t i = 0; i < n; i++) { H ^= b[i]; H *= 1099511628211ull; } }
static void hashPane(TPane* p) {
    hb(&p->mTranslate, 12); hb(&p->mRotate, 12); hb(&p->mScale, 8); hb(&p->mSize, 8); hb(&p->mFlag, 1); hb(p->cols, 16);
    Material* m = p->mpMaterial;
    hb(m->mTevCols, sizeof m->mTevCols);
    hb(m->GetMatColAry(), 4); hb(m->GetTexSRTAry(), sizeof(TexSRT) * m->GetTexSRTCap()); hb(m->GetIndTexSRTAry(), sizeof(TexSRT) * m->GetIndTexSRTCap());
}

static float pickFrame() {
    static const float special[] = {0.0f, -0.0f, 1.0f, 2.0f, 2.0005f, 1.9995f, 39.0f, 40.0f, 7.5f, 1e9f, -3.0f};
    unsigned r = rnd() % 16;
    if (r == 0) { unsigned u = 0x7FC00000u; float f; memcpy(&f, &u, 4); return f; }  // NaN
    if (r < 5) return special[rnd() % 11];
    if (r < 9) return (float)(rnd() % 41);
    return (float)(rnd() % 4000) / 100.0f;
}

static void run(int seed) {
    rs = seed * 7919 + 3;
    res::Pane r; memset(&r, 0, sizeof r); r.scale.x = r.scale.y = 1.0f; r.alpha = 255; r.flag = 1 | 4;
    const int NP = 20, NT = 5;
    std::vector<TPane*> panes; std::vector<Material*> mats;
    for (int i = 0; i < NP; i++) {
        TPane* p = new (malloc(sizeof(TPane))) TPane(&r);
        Material* m = new (malloc(sizeof(Material))) Material();
        m->ReserveGXMem(0, (i & 1) ? 1 : 2, 0, 0, false, 0, 1, false, true, false, false);
        p->mpMaterial = m; panes.push_back(p); mats.push_back(m);
    }
    // transforms: some pane ones, some material ones; links of each bound to random panes / materials
    std::vector<AnimTransformBasic*> trans; std::vector<std::vector<unsigned char>*> blocks;
    std::vector<AnimationLink*> links; std::vector<TPane*> linkPane; std::vector<bool> linkIsPane; std::vector<int> linkTrans;
    for (int t = 0; t < NT; t++) {
        bool paneT = t % 2 == 0; int nc = 2 + rnd() % 4; int fr;
        auto* blk = new std::vector<unsigned char>(makeBlock(nc, paneT, &fr)); blocks.push_back(blk);
        AnimTransformBasic* tr = new (malloc(sizeof(AnimTransformBasic))) AnimTransformBasic();
        const size_t oldSize = sizeof(AnimationLink) * nc;
        const bool fallback = std::getenv("HR_FORCE_FALLBACK") != nullptr;
        const bool cache = detail::PortHudRetainMode() && !fallback;
        if (fallback) maxAllocation = oldSize;
        tr->SetResource((const res::AnimationBlock*)blk->data(), nullptr, nc); tr->mFrame = 0;
        maxAllocation = ~size_t(0);
        if (!tr->mAnimLinkAry || (!cache && lastBytes != oldSize)) std::abort();
        const uintptr_t base = reinterpret_cast<uintptr_t>(tr->mAnimLinkAry);
        for (int i = 0; i < nc; ++i) {
            const auto& link = tr->mAnimLinkAry[i];
            const uintptr_t p = reinterpret_cast<uintptr_t>(link.mPortOps);
            if (cache ? (p < base+oldSize || p >= base+lastBytes || link.mPortOpCap != 6) : p != 0) std::abort();
        }
        trans.push_back(tr);
    }
    auto bind = [&](int ti, int idx, int pi) {
        AnimationLink* l = &trans[ti]->mAnimLinkAry[idx];
        l->Set(trans[ti], idx);
        if (ti % 2 == 0) panes[pi]->AddAnimationLink(l); else mats[pi]->AddAnimationLink(l);
        links.push_back(l); linkIsPane.push_back(ti % 2 == 0); linkPane.push_back(panes[pi]); linkTrans.push_back(ti);
    };
    for (int ti = 0; ti < NT; ti++) for (int c = 0; c < 2; c++) bind(ti, c, rnd() % NP);
    // The same pooled link must stop replaying when its target material's capacities change.
    AnimationLink* capLink = &trans[1]->mAnimLinkAry[0];
    detail::PortAnimateLink(capLink, mats[0]);
    detail::PortAnimateLink(capLink, mats[0]);
    detail::PortAnimateLink(capLink, mats[0]);
    detail::PortAnimateLink(capLink, mats[1]);
    detail::PortAnimateLink(capLink, mats[1]);
    // (a link's idx must be a content of its block: contents are 2..5, indices 0..1 are in range)
    std::vector<float> held(NT, 0.0f); std::vector<int> mode(NT, 0);  // 0 held, 1 running, 2 random
    const bool bench = getenv("HR_BENCH") != nullptr;  // (a static HUD: frames held, no game writes, no hashing: the animation time alone)
    for (int turn = 0; turn < (bench ? 20000 : 7000); turn++) {
        if (bench) { for (TPane* p : panes) p->AnimateSelf(0); continue; }
        for (int t = 0; t < NT; t++) {
            if (rnd() % 40 == 0) mode[t] = rnd() % 3;
            if (mode[t] == 1) held[t] = held[t] + 1.0f; else if (mode[t] == 2) held[t] = pickFrame(); else if (rnd() % 60 == 0) held[t] = pickFrame();
            trans[t]->mFrame = held[t];
        }
        for (int k = rnd() % 4; k > 0; k--) {  // the game writes into animated fields
            TPane* p = panes[rnd() % NP]; int w = rnd() % 4; float v = frand();
            if (w == 0) (&p->mTranslate.x)[rnd() % 3] = v; else if (w == 1) p->SetVisible(rnd() & 1); else if (w == 2) p->mScale.x = v; else p->mpMaterial->GetTexSRTAry()[rnd() % p->mpMaterial->GetTexSRTCap()].translate.x = v;
        }
        if (rnd() % 50 == 0) links[rnd() % links.size()]->SetEnable(rnd() & 1);
        if (rnd() % 120 == 0) { size_t li = rnd() % links.size(); links[li]->Set(trans[linkTrans[li]], rnd() % 2); }  // (rebound to another content: history dropped)
        for (TPane* p : panes) { p->AnimateSelf(0); hashPane(p); }
    }
    for (AnimTransformBasic* tr : trans) { tr->~AnimTransformBasic(); free(tr); }
}
int main() {
    for (int s = 1; s <= 12; s++) run(s);
    if (detail::PortHudRetainMode() == 2 && !std::getenv("HR_FORCE_FALLBACK") && !comparisons) {
        fprintf(stderr, "FAIL: verification lacked replay coverage\n");
        return 1;
    }
    if (std::getenv("HR_FORCE_FALLBACK") && detail::PortHudRetainMode() && refused != 60) std::abort();
    printf("%016llx\n", H);
    if (badLines) { printf("MISMATCH LINES %u\n", badLines); return 1; }
    return 0;
}
