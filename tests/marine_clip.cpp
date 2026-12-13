// The real game loop on a recording GX: hash all quads surviving the
// front end's clip test plus the outgoing TEV and XF state.
#include "Game/Player/MarineSnow.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/MtxUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "JSystem/JUtility/JUTTexture.hpp"
#include "port/marine_clip.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace {
TPos3f view;
Mtx matrix;
GXColor color;
float projection[7], viewport[6];
uint32_t scissor[4];
port::ptclcull::ClipNow clip;
bool valid;
uint8_t buffer[1024];
float points[64][3];
unsigned chans = 1, chanCalls, quadsWithoutChannel;
unsigned expect, primitives; // (GXV_MARINE_BATCH: a primitive of several quads; each quad is recorded as the single one was)
unsigned n, quads, accepted, loads, hiddenTails;
uint64_t digest = 14695981039346656037ull;
uint32_t seed = 123;
void check(bool ok) { if (!ok) std::abort(); }
void hash(const void* p, size_t bytes) {
    for (auto b = static_cast<const uint8_t*>(p); bytes--;)
        digest = (digest ^ *b++) * 1099511628211ull;
}
void state() {
    hash(matrix, sizeof matrix);
    hash(&color, sizeof color);
}
void record() {
    if (!n) return;
    check(n == expect && n % 4 == 0 && __PortGXFifoPtr == buffer + 8 * n);
    const unsigned count = n / 4;
    n = 0;
    for (unsigned q = 0; q < count; ++q) {
        ++quads;
        quadsWithoutChannel += chans == 0;
        if (valid && port::ptclcull::QuadOutside(clip, matrix, points + 4 * q, 4)) continue;
        hash(points + 4 * q, 4 * sizeof points[0]);
        hash(buffer + 32 * q, 32);
        state();
        ++accepted;
    }
}
}

void* operator new[](size_t bytes, int) { return ::operator new[](bytes); }
void JUTTexture::load(GXTexMapID) {}
void JUTTexture::storeTIMG(const ResTIMG*, u8) {}
JUTTexture::~JUTTexture() {}
namespace MR {
const ResTIMG* loadTexFromArc(const char*) { return nullptr; }
f32 getRandom() {
    seed = seed*1664525u + 1013904223u;
    return float(seed >> 8) / 16777216.0f;
}
bool normalizeOrZero(TVec3f* v) {
    float len = std::sqrt(v->dot(*v));
    if (len == 0) return false;
    v->x /= len; v->y /= len; v->z /= len;
    return true;
}
const TPos3f& getCameraViewMtx() { return view; }
TVec3f getCamZdir() { MtxPtr m = view; return TVec3f(m[2][0], m[2][1], m[2][2]); }
TVec3f getCamYdir() { return TVec3f(0, 1, 0); }
MtxPtr tmpMtxTrans(const TVec3f& pos) {
    static Mtx m;
    PSMTXIdentity(m);
    m[0][3] = pos.x; m[1][3] = pos.y; m[2][3] = pos.z;
    return m;
}
}
namespace TDDraw {
void setup(u32, u32, u8) {}
void sendPoint(const TVec3f& p) {
    check(n < expect);
    points[n][0] = p.x; points[n][1] = p.y; points[n][2] = p.z;
    ++n;
}
}
extern "C" {
unsigned port_mtx_profile_begin(const void*) { return 0; }
void port_mtx_profile_end(unsigned, unsigned) {}
uint8_t* __PortGXFifoPtr = buffer;
uint8_t* __PortGXFifoLimit = buffer + sizeof buffer;
void __PortGXFifoOverflow() { std::abort(); }
void port_log_summary(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}
void GXGetProjectionv(f32* p) { std::memcpy(p, projection, sizeof projection); }
void GXGetViewportv(f32* v) { std::memcpy(v, viewport, sizeof viewport); }
void GXGetScissor(u32* l, u32* t, u32* w, u32* h) {
    *l = scissor[0]; *t = scissor[1]; *w = scissor[2]; *h = scissor[3];
}
void GXBegin(GXPrimitive p, GXVtxFmt fmt, u16 count) {
    check(p == GX_QUADS && fmt == GX_VTXFMT0 && count >= 4 && count % 4 == 0 && count <= 64);
    record();
    expect = count;
    ++primitives;
    __PortGXFifoPtr = buffer;
}
void GXLoadPosMtxImm(const Mtx m, u32 id) {
    check(!id);
    record();
    ++loads;
    std::memcpy(matrix, m, sizeof matrix);
}
void GXSetTevColor(GXTevRegID id, GXColor c) {
    check(id == GX_TEVREG0);
    record();
    color = c;
}
void GXSetNumChans(u8 n) { // (GXV_MARINE_FOLD: 0 before the first quad, 1 again after the last)
    check(n <= 1 && n != chans);
    record();
    chans = n;
    ++chanCalls;
}
void GXSetZMode(GXBool, GXCompare, GXBool) {}
void GXSetPointSize(u8, GXTexOffset) {}
void GXSetTevColorIn(GXTevStageID, GXTevColorArg, GXTevColorArg, GXTevColorArg, GXTevColorArg) {}
void GXSetTevAlphaIn(GXTevStageID, GXTevAlphaArg, GXTevAlphaArg, GXTevAlphaArg, GXTevAlphaArg) {}
void GXSetTevColorOp(GXTevStageID, GXTevOp, GXTevBias, GXTevScale, GXBool, GXTevRegID) {}
void GXSetTevAlphaOp(GXTevStageID, GXTevOp, GXTevBias, GXTevScale, GXBool, GXTevRegID) {}
void GXSetTevOrder(GXTevStageID, GXTexCoordID, GXTexMapID, GXChannelID) {}
}

int main() {
    MarineSnow snow;
    auto rand = [] { return 2*MR::getRandom()-1; };
    for (int i = 0; i < 400; ++i) {
        MtxPtr m = view;
        PSMTXIdentity(m);
        const float angle = 3.14f * rand();
        m[0][0] = m[2][2] = std::cos(angle);
        m[2][0] = std::sin(angle); m[0][2] = -m[2][0];
        m[0][3] = 1000*rand(); m[1][3] = 1000*rand();
        m[2][3] = i%11 ? 2000*rand() : 20000;
        TVec3f pos(2500*rand(), 2500*rand(), 2500*rand());
        TVec3f up(rand(), rand(), rand());
        MR::normalizeOrZero(&up);
        projection[0] = i%23 == 0 ? 1.0f : 0.0f;
        projection[1] = 1.3f + rand(); projection[2] = 0.2f*rand();
        projection[3] = 1.6f + rand(); projection[4] = 0.2f*rand();
        viewport[2] = 640; viewport[3] = 480;
        scissor[2] = i%17 ? 640 : 800; scissor[3] = 480;
        valid = port::ptclcull::ClipFromGx(clip, projection, viewport, scissor);
        snow.mFadeStep = i%5 ? 60 : i%60;
        snow.mParticleCount = i%29 ? 16 : 12;
        const unsigned oldQuads = quads, oldLoads = loads;
        snow.draw(pos, up, i%3 ? 5000 : rand()*5000);
        record();
        check(chans == 1); // (as TDDraw::setup left it)
        if (loads > oldLoads) check(quads > oldQuads);
        if (loads == oldLoads+2 && quads == oldQuads+1) ++hiddenTails;
        state();
    }
    delete[] snow.mParticlePositions;
    delete snow.mTexture;
    check(accepted > 10000 && quads > accepted);
    if (std::getenv("GXV_MARINE_CULL")[0] == '1' && !std::getenv("GXV_OVERSCAN")) check(hiddenTails > 10);
    const char* batch = std::getenv("GXV_MARINE_BATCH");
    check(batch && batch[0] == '1' ? primitives <= quads : primitives == quads);
    std::fprintf(stderr, "sent %u quads, %u loads, %u fully clipped tails\n", quads, loads, hiddenTails);
    std::fprintf(stdout, "primitives %s\n", primitives == quads ? "single" : primitives * 2 < quads ? "batched" : "few batched");
    std::fprintf(stderr, "primitives %u\n", primitives);
    const char* fold = std::getenv("GXV_MARINE_FOLD");
    const bool folded = fold && fold[0] == '1' && !std::getenv("GXV_OVERSCAN") && !std::getenv("GXV_DRAWPIPE");
    check(folded ? quadsWithoutChannel == quads && chanCalls >= 2 : chanCalls == 0);
    std::fprintf(stdout, "channels %s\n", folded ? "none" : "one");
    std::printf("visible %u digest %016llx\n", accepted, static_cast<unsigned long long>(digest));
}
