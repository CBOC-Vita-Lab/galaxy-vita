// bash tools/test_hud_null.sh
// GXV_HUD_NULL: the real nw4r Material, Picture and Window. Random materials (default and custom TEV stages, swap tables, channel sources,
// blend modes), corner colours and pane alphas are drawn into a recording GX. For every quad the picture alpha is worked out from the recorded
// registers alone, by a TEV of this file's own, over random texture and konst alphas and points inside the quad.
//  - a pane that Material::PortDrawsNothing calls empty must give an alpha of exactly 0 there, under a blend that then keeps the target;
//  - with the switch, a pane sends either exactly the calls it sent without it or (only when it is empty, from its third draw on) none at all.
#define private public
#define protected public
#include "nw4r/lyt/drawInfo.h"
#include "nw4r/lyt/layout.h"
#include "nw4r/lyt/material.h"
#include "nw4r/lyt/picture.h"
#include "nw4r/lyt/window.h"
#undef private
#undef protected
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
using namespace nw4r;
using namespace nw4r::lyt;

extern "C" void port_log_summary(const char*, ...) {}
extern "C" void port_log(const char*, ...) {}
extern "C" void* MEMAllocFromAllocator(MEMAllocator*, u32 n) { return calloc(1, n * 2); }
extern "C" void MEMFreeToAllocator(MEMAllocator*, void* p) { free(p); }

MEMAllocator* Layout::mspAllocator = nullptr;
Pane::Pane() { Init(); }
#undef vsnprintf
extern "C" int port_snprintf(char* b, size_t n, const char* f, ...) { va_list a; va_start(a, f); const int r = vsnprintf(b, n, f, a); va_end(a); return r; }

static unsigned rs = 5;
static unsigned rnd() { rs = rs * 1103515245u + 12345u; return rs >> 8; }

// ---- the recording GX: the registers that decide an alpha, and a text of every call
struct Stage { int chan = 0xFF, rasSwap = 0, a = 7, b = 7, c = 7, d = 7, op = 0, bias = 0, scale = 0, clamp = 1, out = 0; };
static Stage st[16];
static int nStages, swapA[4], alphaSrc, bType, bSrc, bDst;
static int regA[4], matA;
static std::string calls;
struct Quad { bool hasCol; u8 a[4]; int src, mat, n, type, bs, bd, sw[4], reg[4]; Stage s[16]; };
static std::vector<Quad> quads;
static int vtxAt, colAt;
static bool colDesc;
#define REC(...) do { char recBuf[200]; snprintf(recBuf, sizeof recBuf, __VA_ARGS__); calls += recBuf; calls += '\n'; } while (0)
extern "C" {
void GXSetNumChans(u8 n) { REC("chans %d", n); }
void GXSetChanCtrl(GXChannelID c, GXBool e, GXColorSrc amb, GXColorSrc mat, u32 l, GXDiffuseFn d, GXAttnFn f) {
    if (c == GX_ALPHA0 || c == GX_COLOR0A0) alphaSrc = mat;
    REC("chan %d %d %d %d", c, e, amb, mat);
}
void GXSetChanMatColor(GXChannelID c, GXColor k) { matA = k.a; REC("mat %d %d", c, k.a); }
void GXSetNumTexGens(u8 n) { REC("texgens %d", n); }
void GXSetTexCoordGen2(GXTexCoordID a, GXTexGenType b, GXTexGenSrc c, u32 d, GXBool e, u32 f) { REC("texgen %d %d %d %u", a, b, c, d); }
void GXLoadTexMtxImm(const f32 (*)[4], u32 id, GXTexMtxType) { REC("texmtx %u", id); }
void GXSetTevColorS10(GXTevRegID r, GXColorS10 c) { regA[r] = c.a; REC("tevcol %d %d", r, c.a); }
void GXSetTevKColor(GXTevKColorID r, GXColor c) { REC("k %d %d", r, c.a); }
void GXSetTevSwapModeTable(GXTevSwapSel s, GXTevColorChan, GXTevColorChan, GXTevColorChan, GXTevColorChan a) { swapA[s] = a; REC("table %d %d", s, a); }
void GXSetNumTevStages(u8 n) { nStages = n; REC("stages %d", n); }
void GXSetTevOrder(GXTevStageID s, GXTexCoordID c, GXTexMapID m, GXChannelID h) { st[s].chan = h; REC("order %d %d %d %d", s, c, m, h); }
void GXSetTevSwapMode(GXTevStageID s, GXTevSwapSel r, GXTevSwapSel t) { st[s].rasSwap = r; REC("swap %d %d %d", s, r, t); }
void GXSetTevColorIn(GXTevStageID s, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) { REC("cin %d %d %d %d %d", s, a, b, c, d); }
void GXSetTevAlphaIn(GXTevStageID s, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d) {
    st[s].a = a; st[s].b = b; st[s].c = c; st[s].d = d; REC("ain %d %d %d %d %d", s, a, b, c, d);
}
void GXSetTevColorOp(GXTevStageID s, GXTevOp o, GXTevBias b, GXTevScale c, GXBool k, GXTevRegID r) { REC("cop %d %d %d %d %d %d", s, o, b, c, k, r); }
void GXSetTevAlphaOp(GXTevStageID s, GXTevOp o, GXTevBias b, GXTevScale c, GXBool k, GXTevRegID r) {
    st[s].op = o; st[s].bias = b; st[s].scale = c; st[s].clamp = k; st[s].out = r; REC("aop %d %d %d %d %d %d", s, o, b, c, k, r);
}
void GXSetTevKColorSel(GXTevStageID s, GXTevKColorSel k) { REC("kc %d %d", s, k); }
void GXSetTevKAlphaSel(GXTevStageID s, GXTevKAlphaSel k) { REC("ka %d %d", s, k); }
void GXSetTevIndirect(GXTevStageID s, GXIndTexStageID, GXIndTexFormat, GXIndTexBiasSel, GXIndTexMtxID, GXIndTexWrap, GXIndTexWrap, GXBool, GXBool, GXIndTexAlphaSel) { REC("ind %d", s); }
void GXSetTevDirect(GXTevStageID s) { REC("direct %d", s); }
void GXSetNumIndStages(u8 n) { REC("inds %d", n); }
void GXSetAlphaCompare(GXCompare a, u8 b, GXAlphaOp c, GXCompare d, u8 e) { REC("acmp %d %d %d %d %d", a, b, c, d, e); }
void GXSetBlendMode(GXBlendMode t, GXBlendFactor s, GXBlendFactor d, GXLogicOp o) { bType = t; bSrc = s; bDst = d; REC("blend %d %d %d %d", t, s, d, o); }
void GXLoadPosMtxImm(const f32 (*)[4], u32 id) { REC("pos %u", id); }
void GXSetCurrentMtx(u32 id) { REC("cur %u", id); }
void GXClearVtxDesc() { colDesc = false; REC("clear"); }
void GXSetVtxDesc(GXAttr a, GXAttrType t) { if (a == GX_VA_CLR0) colDesc = true; REC("desc %d %d", a, t); }
void GXSetVtxAttrFmt(GXVtxFmt f, GXAttr a, GXCompCnt c, GXCompType t, u8 s) { REC("fmt %d %d %d %d", a, c, t, s); }
void GXBegin(GXPrimitive p, GXVtxFmt f, u16 n);
}
// The vertices are written to the write gather pipe by inline functions: a plain buffer, read back at the next look.
static uint8_t fifo[1 << 16];
uint8_t* __PortGXFifoPtr = fifo;
uint8_t* __PortGXFifoLimit = fifo + sizeof fifo;
void __PortGXFifoOverflow() { abort(); }
static uint8_t* quadStart;
static void Close(unsigned texCoords) {   // (the quad's bytes: per corner x, y, colour if described, the coordinates)
    if (!quadStart) return;
    const unsigned stride = 8 + (colDesc ? 4 : 0) + 8 * texCoords;
    if (unsigned(__PortGXFifoPtr - quadStart) != 4 * stride) { fprintf(stderr, "FAIL: a quad of %u bytes\n", unsigned(__PortGXFifoPtr - quadStart)); exit(1); }
    Quad& q = quads.back();
    for (int i = 0; i < 4; ++i) q.a[i] = q.hasCol ? quadStart[i * stride + 11] : 0;
    calls.append(reinterpret_cast<char*>(quadStart), 4 * stride);
    quadStart = nullptr;
    __PortGXFifoPtr = fifo;
}
static unsigned texCoordsNow;
void GXBegin(GXPrimitive p, GXVtxFmt f, u16 n) {
    Close(texCoordsNow);
    if (p != GX_QUADS || n != 4) exit(1);
    REC("begin");
    Quad q{};
    q.hasCol = colDesc; q.src = alphaSrc; q.mat = matA; q.n = nStages; q.type = bType; q.bs = bSrc; q.bd = bDst;
    memcpy(q.sw, swapA, sizeof swapA); memcpy(q.reg, regA, sizeof regA); memcpy(q.s, st, sizeof st);
    quads.push_back(q);
    quadStart = __PortGXFifoPtr = fifo;
}

// The alpha one pixel gets: ras 0..255 per component (the colour components are random: a swap table may bring them into the alpha).
static int Pixel(const Quad& q, int rasA) {
    int reg[4] = {(int)(rnd() % 256), q.reg[1], q.reg[2], q.reg[3]};   // (the previous register starts with anything)
    for (int i = 0; i < q.n; ++i) {
        const Stage& s = q.s[i];
        const bool chan = s.chan == GX_COLOR0A0 || s.chan == GX_ALPHA0 || s.chan == GX_COLOR0;
        const int comp[4] = {(int)(rnd() % 256), (int)(rnd() % 256), (int)(rnd() % 256), rasA};
        const int ras = chan ? comp[q.sw[s.rasSwap] & 3] : (int)(rnd() % 256);
        const auto arg = [&](int k) { return k < 4 ? reg[k] : k == GX_CA_TEXA ? int(rnd() % 256) : k == GX_CA_RASA ? ras : k == GX_CA_KONST ? int(rnd() % 256) : 0; };
        const int a = arg(s.a) & 255, b = arg(s.b) & 255, c = arg(s.c) & 255, d = arg(s.d);
        int v;
        if (s.op <= 1) {
            const int c2 = c + (c >> 7);
            const int lerp = (a * (256 - c2) + b * c2) >> 8;
            const int bias = s.bias == GX_TB_ADDHALF ? 128 : s.bias == GX_TB_SUBHALF ? -128 : 0;
            v = d + (s.op ? -lerp : lerp) + bias;
            v = s.scale == GX_CS_SCALE_2 ? v * 2 : s.scale == GX_CS_SCALE_4 ? v * 4 : s.scale == GX_CS_DIVIDE_2 ? v / 2 : v;
        } else {
            v = d + ((s.op & 1 ? a == b : a > b) ? c : 0);
        }
        v = s.clamp ? (v < 0 ? 0 : v > 255 ? 255 : v) : (v < -1024 ? -1024 : v > 1023 ? 1023 : v);
        reg[s.out] = v;
    }
    return reg[q.s[q.n - 1].out] & 255;
}
static bool Empty(const Quad& q) {
    if (q.type != GX_BM_BLEND || q.bs != GX_BL_SRCALPHA || (q.bd != GX_BL_INVSRCALPHA && q.bd != GX_BL_ONE)) return false;
    for (int k = 0; k < 24; ++k) {
        int ras = q.mat;
        if (q.src == GX_SRC_VTX) {
            const int u = rnd() % 256, v = rnd() % 256;
            if (!q.hasCol) return false;
            ras = (q.a[0] * (255 - u) * (255 - v) + q.a[1] * u * (255 - v) + q.a[3] * u * v + q.a[2] * (255 - u) * v + 32512) / 65025;
        }
        if (Pixel(q, ras) != 0) return false;
    }
    return true;
}
static void Clear() { calls.clear(); quads.clear(); quadStart = nullptr; __PortGXFifoPtr = fifo; }

static u8 A() { const unsigned r = rnd() % 8; return r < 5 ? 0 : r == 5 ? 255 : r == 6 ? 1 : rnd() % 256; }
static void Dress(Material& m) {
    const int stages = rnd() % 3 ? 1 + rnd() % 3 : 0;
    m.ReserveGXMem(0, 0, 0, stages, rnd() % 4 == 0, 0, 0, rnd() % 2, rnd() % 2, rnd() % 4 == 0, rnd() % 2);
    m.mGXMemNum.tevStage = stages;
    if (m.IsChanCtrlCap()) m.SetChanCtrl(ChanCtrl(rnd() % 4 ? GX_SRC_VTX : GX_SRC_REG, rnd() % 4 ? GX_SRC_VTX : GX_SRC_REG));
    if (m.IsMatColorCap()) m.SetMatColor(ut::Color(0xFFFFFF00u | A()));
    if (m.IsTevSwapCap()) for (int i = 0; i < 4; ++i) m.GetTevSwapAry()[i].Set(GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GXTevColorChan(rnd() % 3 ? 3 : rnd() % 4));
    if (m.IsBlendModeCap()) {
        const unsigned r = rnd() % 6;
        m.SetBlendMode(r < 3 ? BlendMode() : r == 3 ? BlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_SET)
                       : BlendMode(GXBlendMode(rnd() % 4), GXBlendFactor(rnd() % 8), GXBlendFactor(rnd() % 8), GX_LO_SET));
    }
    for (int i = 0; i < 3; ++i) { GXColorS10 c = {0, 0, 0, s16(rnd() % 2 ? 0 : rnd() % 256)}; m.SetTevColor(i, c); }
    for (int i = 0; i < stages; ++i) {
        TevStage t;
        static const int chans[] = {GX_COLOR0A0, GX_COLOR0A0, GX_COLOR0A0, GX_ALPHA0, GX_COLOR0, GX_COLOR_NULL};
        t.SetOrder(GX_TEXCOORD0, GX_TEXMAP0, GXChannelID(chans[rnd() % 6]), GXTevSwapSel(rnd() % 4), GX_TEV_SWAP0);
        const unsigned form = rnd() % 4;
        if (form == 0) t.SetAlphaIn(GX_CA_ZERO, GX_CA_APREV, GX_CA_RASA, GX_CA_ZERO);
        else if (form == 1) t.SetAlphaIn(GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        else t.SetAlphaIn(GXTevAlphaArg(rnd() % 8), GXTevAlphaArg(rnd() % 8), GXTevAlphaArg(rnd() % 8), GXTevAlphaArg(rnd() % 2 ? 7 : rnd() % 8));
        static const int ops[] = {0, 0, 0, 0, 1, 8, 9, 14, 15};
        t.SetAlphaOp(GXTevOp(ops[rnd() % 9]), GXTevBias(rnd() % 4 ? 0 : rnd() % 3), GXTevScale(rnd() % 4), rnd() % 3 != 0, GXTevRegID(rnd() % 3 ? 0 : rnd() % 4), GX_TEV_KASEL_K0_R);
        m.SetTevStage(i, t);
    }
}

int main() {
    unsigned empty = 0, missed = 0, windows = 0, left = 0;
    DrawInfo info;
    for (int run = 0; run < 300000; ++run) {
        const bool window = run % 4 == 0;
        Material mats[2];
        Dress(mats[0]); Dress(mats[1]);
        const u8 alpha = A();
        ut::Color cols[4];
        const bool allZero = rnd() % 2;
        for (auto& c : cols) c = ut::Color((rnd() << 8) | (allZero ? 0 : A()));
        alignas(16) char mem[sizeof(Window) + sizeof(Picture)];
        Pane* pane;
        Window::Frame frame;
        if (window) {
            // (the frame part of a window draws only with a texture: the content alone goes through DrawSelf here, the frame's proof is asked beside it)
            Window* w = reinterpret_cast<Window*>(mem);
            new (static_cast<Pane*>(w)) Pane();
            memset(static_cast<void*>(reinterpret_cast<char*>(w) + sizeof(Pane)), 0, sizeof(Window) - sizeof(Pane));
            w->mpMaterial = &mats[0];
            for (int i = 0; i < 4; ++i) w->mContent.vtxColors[i] = cols[i];
            pane = w;
        } else {
            Picture* p = new (mem) Picture(u8(0));
            p->mpMaterial = &mats[0];
            for (int i = 0; i < 4; ++i) p->mVtxColors[i] = cols[i];
            pane = p;
        }
        pane->mGlbAlpha = alpha;
        pane->mPortNullDrawn = 0;
        const auto draw = [&](int mode) {
            Clear();
            detail::gPortNullPanes = mode;
            if (window) static_cast<Window*>(pane)->Window::DrawContent(math::VEC2(0, 0), WindowFrameSize{}, alpha);
            else static_cast<Picture*>(pane)->Picture::DrawSelf(info);
            detail::gPortNullPanes = 0;
            Close(0);
        };
        draw(0);
        const std::string plain = calls;
        if (quads.size() != 1) { fprintf(stderr, "FAIL: %zu quads\n", quads.size()); return 1; }
        const bool isEmpty = Empty(quads[0]);
        const bool says = mats[0].PortDrawsNothing(cols, alpha);
        if (says && !isEmpty) { fprintf(stderr, "FAIL: run %d: called empty, but a pixel changes\n%s\n", run, plain.c_str()); return 1; }
        empty += says; missed += isEmpty && !says; windows += window && says;
        if (!window) {
            draw(2);
            if (calls != plain) { fprintf(stderr, "FAIL: run %d: counting changed the calls\n", run); return 1; }
            for (int k = 0; k < 4; ++k) {
                draw(1);
                const bool none = says && k >= 2;
                if (none ? !calls.empty() : calls != plain) { fprintf(stderr, "FAIL: run %d draw %d: %s\n", run, k, none ? "drawn" : "other calls"); return 1; }
                left += none;
            }
        }
        pane->mpMaterial = nullptr;
    }
    if (empty < 1000 || left < 1000) { fprintf(stderr, "FAIL: nothing tested\n"); return 1; }
    printf("hud-null: 300000 random panes: %u called empty, none of them changes a pixel; %u more look empty and are drawn all the same; %u draws left out, every other draw's calls equal\n",
           empty, missed, left);
}
