// GX as a recorder of ALL the state the JPA units set (tests/jpa_ptcl_idle.cpp). Plain C++, C linkage; integer arguments arrive in registers.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
static uint8_t sFifo[1 << 16];
typedef std::map<std::string, uint64_t> State;
State gState;
unsigned long long gGx = 0;
float gProj[7], gVp[6];
unsigned gScis[4];
void idle_record(uint64_t what);
static uint64_t H(const void* p, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
static void Set(const char* f, uint64_t key, uint64_t v) { ++gGx; gState[std::string(f) + "/" + std::to_string(key)] = v; }
#define M(x) (static_cast<uint32_t>(x))
#define F0K(name, n) \
    void name(int a, int b, int c, int d, int e, int f) { const uint32_t v[6] = {n > 0 ? M(a) : 0, n > 1 ? M(b) : 0, n > 2 ? M(c) : 0, n > 3 ? M(d) : 0, n > 4 ? M(e) : 0, n > 5 ? M(f) : 0}; Set(#name, 0, H(v, sizeof v)); }
#define F1K(name, n) \
    void name(int k, int a, int b, int c, int d, int e) { const uint32_t v[5] = {n > 0 ? M(a) : 0, n > 1 ? M(b) : 0, n > 2 ? M(c) : 0, n > 3 ? M(d) : 0, n > 4 ? M(e) : 0}; Set(#name, M(k), H(v, sizeof v)); }
extern "C" {
uint8_t* __PortGXFifoPtr = sFifo;
uint8_t* __PortGXFifoLimit = sFifo + sizeof(sFifo) - 256;
void __PortGXFifoOverflow(void) { __PortGXFifoPtr = sFifo; }
unsigned port_mtx_profile_begin(const void*) { return 0; }
void port_mtx_profile_end(unsigned, unsigned) {}
uint32_t __PortGXDrawSerial = 0;
int port_snprintf(char* b, size_t n, const char* f, ...) { va_list a; va_start(a, f); const int r = vsnprintf(b, n, f, a); va_end(a); return r; }
struct C4 { uint8_t r, g, b, a; };
void GXLoadPosMtxImm(const float m[3][4], unsigned id) { Set("PosMtx", id, H(m, 48)); }
void GXLoadTexMtxImm(const float m[][4], unsigned id, int type) { Set("TexMtx", id, H(m, type == 1 ? 32 : 48)); }
void GXSetTevColor(int id, C4 c) { uint32_t v; memcpy(&v, &c, 4); Set("TevColor", M(id), v); }
void GXSetArray(int attr, const void* base, int stride) { const uintptr_t v[2] = {reinterpret_cast<uintptr_t>(base), static_cast<uintptr_t>(stride & 255)}; Set("Array", M(attr), H(v, sizeof v)); }
void GXCallDisplayList(const void* list, unsigned n) { ++gGx; ++__PortGXDrawSerial; idle_record(H(list, n)); }
void GXBegin(int prim, int fmt, int n) { ++gGx; ++__PortGXDrawSerial; const int v[3] = {prim, fmt, n & 0xFFFF}; idle_record(H(v, sizeof v)); }
void GXGetProjectionv(float* p) { memcpy(p, gProj, sizeof gProj); }
void GXGetViewportv(float* v) { memcpy(v, gVp, sizeof gVp); }
void GXGetScissor(unsigned* l, unsigned* t, unsigned* w, unsigned* h) { *l = gScis[0]; *t = gScis[1]; *w = gScis[2]; *h = gScis[3]; }
void GXSetIndTexMtx(int id, const float m[2][3], int scale) { Set("IndTexMtx", M(id), H(m, 24, M(scale))); }
F0K(GXSetBlendMode, 4) F0K(GXSetZMode, 3) F0K(GXSetAlphaCompare, 5) F0K(GXSetZCompLoc, 1) F0K(GXSetClipMode, 1)
F0K(GXSetNumTevStages, 1) F0K(GXSetNumIndStages, 1) F0K(GXSetNumTexGens, 1) F0K(GXSetPointSize, 2) F0K(GXSetLineWidth, 2)
F1K(GXSetMisc, 1) F1K(GXSetVtxDesc, 1)
F1K(GXSetTevColorIn, 4) F1K(GXSetTevAlphaIn, 4) F1K(GXSetTevColorOp, 5) F1K(GXSetTevAlphaOp, 5) F1K(GXSetTevOrder, 3)
F1K(GXSetIndTexOrder, 2) F1K(GXSetIndTexCoordScale, 2)
void GXSetTexCoordGen2(int k, int a, int b, int c, int d, int e) { const uint32_t v[5] = {M(a), M(b), M(c), M(d) & 255, M(e)}; Set("GXSetTexCoordGen2", M(k), H(v, sizeof v)); }
void GXSetTevDirect(int s) { Set("TevIndirect", M(s), 0); }
void GXSetTevIndirect(int s, int a, int b, int c, int d, int e) { const uint32_t v[5] = {M(a), M(b), M(c), M(d), M(e)}; Set("TevIndirect", M(s), H(v, sizeof v)); }
}
enum _GXTexMapID {};
struct JPAEmitterWorkData;
class JPABaseParticle;
class JKRHeap { public: static void* alloc(unsigned int size, int, JKRHeap*); };
void* JKRHeap::alloc(unsigned int size, int, JKRHeap*) { return malloc(size); }
class JPAKeyBlock { public: float calc(float); };
float JPAKeyBlock::calc(float) { return 0.0f; }
class JUTTexture { public: void load(_GXTexMapID); };
void JUTTexture::load(_GXTexMapID m) { Set("TexMap", M(m), reinterpret_cast<uintptr_t>(this)); }
