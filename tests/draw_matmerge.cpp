// GXV_J3D_MATMERGE / GXV_J3D_MERGEHEAP on the host: the production draw buffers (DrawBuffer.cpp callMergedList / makeMergedList) and list
// objects (J3DPacket.cpp: the real beginDL / endDL, beginDiffDL / endDiffDL) over the scene of tests/draw_replay25.cpp, with a stand-in for the
// two scene heaps of the console (solid heaps: getHeapType() 'SLID').
//
// A small front end, ONE PICTURE BEHIND the game as the real one may be, reads the state lists of picture N-1 after picture N was drawn and
// keeps the BP / XF registers; at every shape it hashes all of them. The output of two processes is compared (tools/test_draw_matmerge.sh):
// the registers at every shape must be those of GXV_J3D_MATMERGE=0, whatever is merged. The lists change on every picture, now and then,
// or are written again with the same bytes; packets come and go, are hidden, and the first one of a drawer changes.
// The last line of stderr says what was merged. T_FREE: the free bytes of the large heap. T_HEAP=exp: expanding heaps.
// T_VER=<n>: the lists' versions start there (4294967290: they wrap in the run). A drawer whose first packet is left out of a picture
// (GXV_PLANT_DRAWCULL) sends no differed list for it, so none may arrive merged: "first out" counts those with a differed list.
// T_MUT=raw: at picture 60 a list is changed behind its version's back (the negative control: 1 must be stale, 2 must count it).
#define T_MATMERGE 1
#include "draw_replay25.cpp"
#include "JSystem/JKernel/JKRSolidHeap.hpp"
#include <revolution/gd/GDBase.h>

static s32 gFree = 64 << 20;
static bool gExp = false;
JSUPtrLink::JSUPtrLink(void* p) : mData(p), mPtrList(nullptr), mPrev(nullptr), mNext(nullptr) {}
JSUPtrLink::~JSUPtrLink() {}
JSUPtrList::~JSUPtrList() {}
void JSUPtrList::initiate() {}
JKRDisposer::JKRDisposer() : mHeap(nullptr), mLink(this) {}
JKRDisposer::~JKRDisposer() {}
JKRHeap::JKRHeap(void*, u32, JKRHeap*, bool) : mChildTree(this) {}
JKRHeap::~JKRHeap() {}
void JKRHeap::callAllDisposer() {}
bool JKRHeap::dump_sort() { return true; }
s32 JKRHeap::do_changeGroupID(u8) { return 0; }
u8 JKRHeap::do_getCurrentGroupId() { return 0; }
void JKRHeap::state_register(TState*, u32) const {}
bool JKRHeap::state_compare(const TState&, const TState&) const { return true; }
void JKRHeap::state_dump(const TState&) const {}
struct SceneHeap : JKRHeap {
    SceneHeap() : JKRHeap(nullptr, 0, nullptr, false) {}
    u32 getHeapType() override { return gExp ? 'EXPH' : 'SLID'; }
    bool check() override { return true; }
    bool dump() override { return true; }
    void do_destroy() override {}
    void* do_alloc(u32, int) override { return nullptr; }
    void do_free(void*) override {}
    void do_freeAll() override {}
    void do_freeTail() override {}
    void do_fillFreeArea() override {}
    s32 do_resize(void*, u32) override { return 0; }
    s32 do_getSize(void*) override { return 0; }
    s32 do_getFreeSize() override { return gFree; }
    void* do_getMaxFreeBlock() override { return nullptr; }
    s32 do_getTotalFreeSize() override { return gFree; }
};
static SceneHeap* gNapa;
static SceneHeap* gGddr;
s32 JKRHeap::getFreeSize() { return gFree; }
JKRHeap* JKRHeap::findFromRoot(void* p) { return InArena(p) ? gNapa : nullptr; }
static u32 gBlocks = 0, gBlockBytes = 0;
void* JKRHeap::alloc(u32 n, int align, JKRHeap* heap) {
    if (heap != (gExp ? gNapa : gGddr) || static_cast< s32 >(n) > gFree) abort();
    gFree -= static_cast< s32 >(n);
    ++gBlocks;
    gBlockBytes += n;
    return ArenaAlloc(n, static_cast< size_t >(align));
}
namespace MR {
JKRSolidHeap* getSceneHeapNapa() { return reinterpret_cast< JKRSolidHeap* >(static_cast< JKRHeap* >(gNapa)); }
JKRSolidHeap* getSceneHeapGDDR3() { return reinterpret_cast< JKRSolidHeap* >(static_cast< JKRHeap* >(gGddr)); }
}  // namespace MR

// ---------------------------------------------------------------- the front end's registers
static u32 gBP[256 + 16], gXFReg[256], gXFMem[0x1000];
static u32 gMask = 0xFFFFFFu, gShapes = 0;
static uint64_t gHash = 1469598103934665603ull;
static u32 Be(const u8* p) { return (static_cast< u32 >(p[0]) << 24) | (static_cast< u32 >(p[1]) << 16) | (static_cast< u32 >(p[2]) << 8) | p[3]; }
static void Read(const u8* p, u32 n) {
    if (n == 0 || p == nullptr) return;
    if (p[0] == 0x90) {  // a shape
        ++gShapes;
        gHash = Fnv(Fnv(Fnv(gHash, gBP, sizeof gBP), gXFReg, sizeof gXFReg), gXFMem, sizeof gXFMem);
        return;
    }
    if (p[0] == 0x77 || p[0] == 0x00) return;  // (the fixture's list with deferred state; its empty vertex format lists)
    const u8* const end = p + n;
    while (p < end) {
        if (*p == 0x00) { ++p; continue; }
        if (*p == 0x61) {
            const u32 rv = Be(p + 1), reg = rv >> 24;
            p += 5;
            if (reg == 0xFE) { gMask = rv & 0xFFFFFFu; continue; }
            const u32 k = reg >= 0xE0 && reg <= 0xE7 ? 256u + (((reg - 0xE0) << 1) | ((rv >> 23) & 1u)) : reg;
            gBP[k] = (gBP[k] & ~gMask) | (rv & gMask);
            gMask = 0xFFFFFFu;
        } else if (*p == 0x08) {
            p += 6;
        } else if (*p == 0x10) {
            const u32 count = ((static_cast< u32 >(p[1]) << 8) | p[2]) + 1u, addr = (static_cast< u32 >(p[3]) << 8) | p[4];
            for (u32 i = 0; i < count; ++i) {
                const u32 a = addr + i, w = Be(p + 5 + 4 * i);
                if (a < 0x1000) gXFMem[a] = w;
                else if (a < 0x1100) gXFReg[a - 0x1000] = w;
                else abort();
            }
            p += 5 + 4 * count;
        } else {
            abort();
        }
    }
}

// ---------------------------------------------------------------- the lists, written with J3D's own writers
static void Bp(u32 reg, u32 v) { GDWriteBPCmd((reg << 24) | (v & 0xFFFFFFu)); }
static void Xf(u32 addr, u32 n, u32 v) {
    GDWrite_u8(0x10);
    GDWrite_u16(static_cast< u16 >(n - 1));
    GDWrite_u16(static_cast< u16 >(addr));
    for (u32 i = 0; i < n; ++i) GDWrite_u32(v * 2654435761u + i);
}
static void Body(u32 kind, u32 v, bool diff) {
    Bp(0xE0, v & 0x7FFFFF);
    Bp(0xE0, 0x800000 | (v * 3 & 0x7FFFFF));
    Bp(0x28 + (diff ? kind % 3 : 0), v * 5);
    if (!diff) {
        for (u32 r = 0; r < 6; ++r) Bp(0xC0 + r, v + r);
        Bp(0xFE, 0x00FF);  // (a masked write)
        Bp(0x41, v);
        Xf(0x1009, 6, v);
        Xf(0x1040, 3, v + 1);
        Xf(0x78, 8, v + 2);
        return;
    }
    if (kind & 1) Xf(0x100A, 2, v + 7);     // (part of the material's block)
    if (kind & 2) Xf(0x78, 8, v + 8);       // (the material's matrix whole)
    if (kind & 4) Bp(0xC3, v + 9);
    if (kind == 7) { GDWrite_u8(0x08); GDWrite_u8(0x50); GDWrite_u32(v); }  // (a CP register: never merged)
    if (kind == 6) Xf(0x1018, 1, v);        // (the matrix index: never merged)
}
static void WriteDiff(J3DDisplayListObj* dl, u32 kind, u32 v) {
    dl->beginDiffDL();
    Body(kind, v, true);
    dl->endDiffDL();
}
static void WriteMat(J3DDisplayListObj* dl, u32 v) {
    dl->beginDL();
    Body(0, v, false);
    dl->endDL();
}
static void Lists(int frame) {
    for (int a = 0; a < kActors; ++a) {
        MActor& A = gA[a];
        if (a % 4 == 2 && A.diff[0] != nullptr) std::swap(A.diff[0]->mpDisplayList[0], A.diff[0]->mpDisplayList[1]);  // (undo the fixture's bare swap)
        for (int m = 0; m < gD[A.d].nmat; ++m) {
            if (A.diff[m] == nullptr) continue;
            // the actors of a model share a value now and then (GXV_J3D_DIFFSKIP); every picture / every 11th / once / again with the same bytes
            const u32 kind = static_cast< u32 >(a * 3 + m) % 8, how = static_cast< u32 >(a / kData + m) % 4;
            const u32 v = how == 0 ? static_cast< u32 >(frame) : how == 1 ? static_cast< u32 >(frame / 11) : static_cast< u32 >(a % 3);
            if (frame == 0 || how != 2) WriteDiff(A.diff[m], kind, v + 100u * static_cast< u32 >(m));
        }
    }
    for (int d = 0; d < kData; ++d) {
        for (int m = 0; m < gD[d].nmat; ++m) {
            J3DDisplayListObj* dl = gD[d].matPacket[m]->mpDisplayListObj;
            if (frame == 0) {  // (room for the real list, two buffers)
                for (int i = 0; i < 2; ++i) dl->mpDisplayList[i] = ArenaAlloc(256, 32);
                dl->mMaxSize = 256;
            }
            const u32 every = (d + m) % 4 == 0 ? 17u : (d + m) % 4 == 1 ? 1u : 1000u;
            if (frame == 0 || every == 17u) WriteMat(dl, static_cast< u32 >(d * 8 + m) + static_cast< u32 >(frame) / every);
            else if (every == 1u && d == 3) WriteMat(dl, static_cast< u32 >(d * 8 + m));  // (patched every picture with the same bytes)
        }
    }
}

int main(int argc, char** argv) {
    const int frames = argc > 1 ? atoi(argv[1]) : 200;
    const unsigned seed = argc > 2 ? static_cast< unsigned >(atoi(argv[2])) : 1u;
    gFree = EnvInt("T_FREE", 64 << 20);
    gExp = EnvStr("T_HEAP") != nullptr;
    const bool raw = EnvStr("T_MUT") != nullptr && !std::strcmp(EnvStr("T_MUT"), "raw");
    gFifoSize = 16384;
    gFifoBase = static_cast< uint8_t* >(std::calloc(1, gFifoSize + 64));
    __PortGXFifoPtr = gFifoBase;
    __PortGXFifoLimit = gFifoBase + gFifoSize - 16;
    gArenaOn = true;
    gNapa = new SceneHeap();
    gGddr = new SceneHeap();
    Build(seed);
    if (EnvStr("T_VER") != nullptr) {
        const u32 ver = static_cast< u32 >(strtoul(EnvStr("T_VER"), nullptr, 0));
        for (MActor& A : gA) for (J3DDisplayListObj* dl : A.diff) if (dl != nullptr) dl->mPortVer = ver;
        for (MData& D : gD) for (int m = 0; m < D.nmat; ++m) D.matPacket[m]->mpDisplayListObj->mPortVer = ver;
    }
    std::vector< std::pair< const u8*, u32 > > behind;
    size_t calls = 0;
    u32 firstOut = 0;
    for (int frame = 0; frame <= frames; ++frame) {
        port_j3d_picture_begin();
        if (raw && frame == 60) {
            for (auto& c : behind) Read(c.first, c.second);  // (the raw write below is not double-buffered)
            behind.clear();
            for (int d = 0; d < kData; ++d) {
                for (int m = 0; m < gD[d].nmat; ++m) {
                    for (int i = 0; i < 2; ++i) static_cast< u8* >(gD[d].matPacket[m]->mpDisplayListObj->mpDisplayList[i])[19] ^= 0x55;  // (BP 0xC0: no differed list writes it)
                }
            }
        }
        Mutate(frame);
        Lists(frame);
        gCalls.clear();
        gOut.clear();
        __PortGXFifoPtr = gFifoBase;
        J3DShape::sOldVcdVatCmd = nullptr;
        for (int d = 0; d < kData; ++d) {
            for (int m = 0; m < gD[d].nmat; ++m) {
                if (gD[d].drawer[m]->mNumPackets == 0) continue;
                const J3DShapePacket* first = gD[d].drawer[m]->mPackets[0]->mShapePacket;
                firstOut += first->mpDisplayListObj != nullptr && first->mpModel->mPortCullPicture == J3DPortPicture() ? 1u : 0u;
                gD[d].drawer[m]->draw();
            }
        }
        calls += gCalls.size();
        for (auto& c : behind) Read(c.first, c.second);
        behind.swap(gCalls);
        printf("F %d shapes %u registers %016llx\n", frame - 1, gShapes, static_cast< unsigned long long >(gHash));
    }
    const J3DPortListStats& s = gJ3DPortListStats;
    fprintf(stderr, "matmerge: drawers %u merged %u made %u noroom %u wrong %u calls %zu blocks %u bytes %u firstout %u\n", s.drawers, s.matMerged, s.mergeWrites,
            s.mergeNoRoom, s.mergeWrong, calls, gBlocks, gBlockBytes, firstOut);
    return 0;
}
