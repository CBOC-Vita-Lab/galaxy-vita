// Bee Mushroom crash, the material-count half (#31 #32 #38 #39, PR #40), on the host with AddressSanitizer, against the REAL code of
// decomp/src/Game/LiveActor/DisplayListMaker.cpp, Game/Animation/MaterialAnmBuffer.cpp (getDiffFlag) and JSystem/J3DGraphBase/J3DPacket.cpp
// (the differed lists, endDiffDL).
//
// The cause (see the report): MarioActor makes ONE DisplayListMaker (flag arrays of the normal body's material count, 9) and the ONE
// MaterialAnmBuffer of the "MarioAnime" holder (also 9 entries) and points the maker at the bee body (10 materials) in
// MarioActor::changeDisplayMode. Everything indexed by material number is then asked for number 9, and the flags it gets decide the
// size of the differed list written into the bee body's buffers (0x40 bytes, fog only).
//   dl_maker_growth exact     a model whose count never changes: lists byte for byte what a plain reference writes, no growth, no log line
//   dl_maker_growth anmbuf    MaterialAnmBuffer::getDiffFlag(9) of a 9-entry buffer: 0, no read past the end (ASan)
//   dl_maker_growth retarget  the maker built for 9 materials, pointed at a 10-material body: its arrays grow to 10, every one of the 10
//                             materials is refreshed (none left out), nothing is read or written out of bounds, the log line names the growth
//   dl_maker_growth regrow    a differed list longer than its 0x40-byte buffer is STORED (the buffers grow), not dropped: bytes equal the
//                             list the plain reference made; a second identical diff is "kept" (no growth again)
//   dl_maker_growth worker    the same growth with the material overlap's worker flag set (host heap, nothing of the game's allocator)
// tools/test_dl_maker_growth.sh builds it (and the negative control against the code before the fix: it must fail).
#ifdef NDEBUG
#error "tests/dl_maker_growth.cpp needs assert()"
#endif
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Game/Animation/MaterialAnmBuffer.hpp"
#include "Game/LiveActor/DisplayListMaker.hpp"
#include "Game/System/ResourceHolder.hpp"
#include "Game/Util.hpp"
#include "JSystem/J3DGraphAnimator/J3DModel.hpp"
#include "JSystem/J3DGraphAnimator/J3DModelData.hpp"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.hpp"
#include "JSystem/J3DGraphBase/J3DMaterial.hpp"
#include "JSystem/J3DGraphBase/J3DPacket.hpp"
#include "JSystem/J3DGraphBase/J3DShape.hpp"
#include "JSystem/J3DGraphBase/J3DShapeMtx.hpp"
#include "JSystem/J3DGraphBase/J3DSys.hpp"
#include "JSystem/J3DGraphBase/J3DVertex.hpp"
#include "revolution/gd/GDBase.h"

#ifdef OLD_CODE  // (the negative control: the code before the fix has no setModel / reserve / mFlagNum)
#define SET_MODEL(maker, m) ((maker).mModel = (m))
#else
#define SET_MODEL(maker, m) ((maker).setModel(m))
#endif

// ---- what the three files link against, outside what they test (the same stubs as tests/dl_lazy_retarget.cpp)
bool J3DShapeMtx::sLODFlag;
void* J3DShape::sOldVcdVatCmd;
J3DDrawBuffer::sortFunc J3DDrawBuffer::sortFuncTable[6];
J3DTexGenBlock* J3DDifferedTexMtx::sTexGenBlock;
J3DTexMtxObj* J3DDifferedTexMtx::sTexMtxObj;
void J3DPacket::draw() {}
void J3DModelData::syncJ3DSysFlags() const {}
void J3DVertexBuffer::setArray() const {}
void J3DShape::loadPreDrawSetting() const {}
J3DSys::J3DSys() {}
J3DSys j3dSys;
extern "C" {
void DCFlushRange(void*, u32) {}
void DCStoreRange(void*, u32) {}
BOOL OSDisableInterrupts() { return 0; }
BOOL OSRestoreInterrupts(BOOL) { return 0; }
void GXCallDisplayList(const void*, u32) {}
}
void* operator new[](size_t size, int align) {  // (JKRHeap's aligned new: exact-size blocks, so that AddressSanitizer sees the end of each)
    void* p = nullptr;
    if (posix_memalign(&p, static_cast< size_t >(align < 0 ? -align : align), size) != 0) abort();
    return p;
}
struct PortJ3nEmit { const void* ra; u32 kind, calls, amount; };
extern "C" {
int __PortArrKeep;
int __PortGXJ3nMode(void) { return 0; }
int __PortJ3nEmitOn;
int __PortJ3nEmitTake(PortJ3nEmit*, int, u32* lost) { *lost = 0; return 0; }
int port_sc_turn;
void port_stream_census_model_begin2(const void*, unsigned) {}
void port_stream_census_model_end(void) {}
void* port_host_alloc(size_t size, int align) {
    void* p = nullptr;
    if (posix_memalign(&p, static_cast< size_t >(align), size) != 0) abort();
    return p;
}
void port_host_free(void* p) { free(p); }
void port_par_dl_game_enter(void) {}
}
static int sFatal = 0, sGrown = 0, sMakerGrown = 0;
extern "C" void port_log(const char*, ...) {}
extern "C" void port_log_summary(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char line[512];
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    printf("log: %s\n", line);
    if (strncmp(line, "FATAL: display list overflow", 28) == 0) ++sFatal;
    if (strncmp(line, "j3d: differed list buffer grown", 31) == 0) ++sGrown;
    if (strncmp(line, "dlmaker: flag arrays grown", 26) == 0) ++sMakerGrown;
}
extern "C" const char* port_dl_owner_name(void) { return "MarioActor"; }
extern "C" int port_starbatch_dl_mode(void) { return 0; }
extern "C" int port_starbatch_far_on(void) { return 0; }
extern "C" void port_starbatch_dl_counts(unsigned* out) { (void)out; }
extern "C" void port_starbatch_far_counts(unsigned* out) { (void)out; }

// ---- DisplayListMaker.cpp's other links
namespace MR {
void zeroMemory(void* p, u32 n) { memset(p, 0, n); }
ProhibitSchedulerAndInterrupts::ProhibitSchedulerAndInterrupts(bool) {}
ProhibitSchedulerAndInterrupts::~ProhibitSchedulerAndInterrupts() {}
}  // namespace MR

// ---- J3DMaterial: the one thing the maker asks of it is diff(flag), which writes the differed list the flag asks for, as
// J3DMaterial::diff does for fog (6 BP writes) and for each texture number (4 BP writes), into the list of J3D_MSYS's material packet
static void BP(u32 v) {
    GDWrite_u8(0x61);
    GDWrite_u32(v);
}
static void WriteList(J3DDisplayListObj* obj, u32 flag) {
    obj->beginDiffDL();
    const int textures = static_cast< int >((flag >> 16) & 0xF);  // (the real flag keeps the texture number count in bits 16..19)
    for (int t = 0; t < textures; t++) {
        for (u8 r : {0x94, 0x88, 0x80, 0x84}) BP(static_cast< u32 >(r + t) << 24 | 0x000195);
    }
    if (flag & 0x10000000) {
        for (u8 r : {0xEE, 0xEF, 0xF0, 0xF1, 0xF2, 0xE8}) BP(static_cast< u32 >(r) << 24 | 0x00FFFF);
    }
    obj->endDiffDL();
}
struct TestMat : J3DMaterial {
    void diff(u32 flag) override { WriteList(J3D_MSYS.getMatPacket()->mpInitShapePacket->getDisplayListObj(), flag); }
};
void J3DMaterial::diff(u32) {}
void J3DMaterial::initialize() {}
void J3DMaterial::loadSharedDL() {}
void J3DMaterial::calcDiffTexMtx(const Mtx) {}
void J3DMaterial::makeDisplayList() {}
void J3DMaterial::makeSharedDisplayList() {}
void J3DMaterial::calc(const Mtx) {}
void J3DMaterial::load() {}
void J3DMaterial::patch() {}
void J3DMaterial::reset() {}
void J3DMaterial::change() {}

// ---- a body: N materials, each with a material packet, a shape packet and a differed list of `bufFlag`'s size
struct Body {
    alignas(16) u8 modelStore[sizeof(J3DModel)];
    alignas(16) u8 dataStore[sizeof(J3DModelData)];
    std::vector< J3DMatPacket > mat;
    std::vector< J3DShapePacket > shape;
    std::vector< TestMat > node;
    std::vector< J3DMaterial* > nodePtr;
    J3DModel* model() { return reinterpret_cast< J3DModel* >(modelStore); }
    J3DModelData* data() { return reinterpret_cast< J3DModelData* >(dataStore); }
    // bufSize: the differed list's buffer size, made as newDifferedDisplayList(fog only) = 0x40
    Body(u16 n, u32 bufSize) : mat(n), shape(n), node(n), nodePtr(n) {
        memset(modelStore, 0, sizeof modelStore);
        memset(dataStore, 0, sizeof dataStore);
        for (u16 i = 0; i < n; i++) {
            assert(shape[i].newDisplayList(bufSize) == kJ3DError_Success);
            mat[i].mpInitShapePacket = &shape[i];
            nodePtr[i] = &node[i];
        }
        data()->mMaterialTable.mMaterialNum = n;
        data()->mMaterialTable.mMaterialNodePointer = nodePtr.data();
        model()->mModelData = data();
        model()->mMatPacket = mat.data();
    }
    J3DDisplayListObj* list(u16 i) { return shape[i].getDisplayListObj(); }
};

// the bytes a plain run writes for `flag` (the reference: the same writer, into a large buffer of its own)
static std::vector< u8 > Reference(u32 flag) {
    J3DShapePacket p;
    assert(p.newDisplayList(0x400) == kJ3DError_Success);
    WriteList(p.getDisplayListObj(), flag);
    J3DDisplayListObj* o = p.getDisplayListObj();
    return std::vector< u8 >(o->getDisplayList(0), o->getDisplayList(0) + o->mSize);
}
static bool Holds(J3DDisplayListObj* o, u32 flag) {
    const std::vector< u8 > ref = Reference(flag);
    return o->mSize == ref.size() && memcmp(o->getDisplayList(0), ref.data(), ref.size()) == 0;
}

// the "MarioAnime" holder's buffer: exactly `n` entries, nothing after them (AddressSanitizer sees a read past the end)
struct Holder {
    alignas(16) u8 store[sizeof(ResourceHolder)];
    alignas(16) u8 bufStore[sizeof(MaterialAnmBuffer)];
    MaterialAnmBuffer& buf;
    Holder(u16 n, u32 flag0, u32 flag1) : buf(*reinterpret_cast< MaterialAnmBuffer* >(bufStore)) {
        memset(store, 0, sizeof store);
        memset(bufStore, 0, sizeof bufStore);
        buf._0 = nullptr;
        buf._4 = static_cast< u32* >(malloc(n * sizeof(u32)));
        memset(buf._4, 0, n * sizeof(u32));
        buf._4[0] = flag0;
        if (n > 1) buf._4[1] = flag1;
#ifndef OLD_CODE
        buf.mFlagNum = n;
#endif
        reinterpret_cast< ResourceHolder* >(store)->mMaterialBuf = &buf;
    }
    ResourceHolder* res() { return reinterpret_cast< ResourceHolder* >(store); }
};

static const u32 kFog = 0x10000000, kTwoTex = 0x20000;  // (Mario's flags: fog + two texture numbers = 0x60 bytes; fog alone 0x40 with padding)

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "retarget";
    setenv("GXV_DL_GUARD", "1", 1);
    setenv("GXV_J3D_DIFFKEEP", "1", 1);
    gPortParDlRun = false;

    if (strcmp(mode, "exact") == 0) {
        // 9 materials, the count never changes: lists as the reference writes them, arrays of exactly 9 (ASan), no growth
        Body body(9, 0xC0);
        Holder h(9, kTwoTex, 0);
        DisplayListMaker maker(body.model(), h.res());
        maker.onBothFlagAll(kFog);
        maker.onBothFlag(0, kTwoTex);
        maker.diff();
        assert(sMakerGrown == 0 && sGrown == 0 && sFatal == 0);
        assert(Holds(body.list(0), kFog | kTwoTex | 0));  // (material 0: fog + Mario's buffer flag)
        for (u16 i = 1; i < 9; i++) assert(Holds(body.list(i), kFog));
        assert(maker.getDiffFlag(0) == (kFog | kTwoTex) && maker.getDiffFlag(8) == kFog && maker.getDiffFlag(9) == 0);
        printf("dl_maker_growth exact: ok\n");
        return 0;
    }
    if (strcmp(mode, "anmbuf") == 0) {
        Holder h(9, kTwoTex, 0);
        assert(h.buf.getDiffFlag(0) == kTwoTex && h.buf.getDiffFlag(8) == 0);
        assert(h.buf.getDiffFlag(9) == 0);  // (the bee's tenth material: no read past the nine entries)
        assert(h.buf.getDiffFlag(10) == 0 && h.buf.getDiffFlag(-1) == 0);
        printf("dl_maker_growth anmbuf: ok\n");
        return 0;
    }

    Body normal(9, 0xC0);   // Mario's body: lists sized for fog + two texture numbers
    Body bee(10, 0x40);     // BeeMario's body: one material more, differed lists sized for fog only
    Holder h(9, kTwoTex, kTwoTex);
    DisplayListMaker maker(normal.model(), h.res());
    maker.onBothFlagAll(kFog);
    maker.diff();
    assert(sMakerGrown == 0 && Holds(normal.list(0), kFog | kTwoTex) && Holds(normal.list(8), kFog));

    if (strcmp(mode, "retarget") == 0 || strcmp(mode, "worker") == 0) {
        gPortParDlRun = strcmp(mode, "worker") == 0;
        SET_MODEL(maker, bee.model());  // MarioActor::changeDisplayMode(2)
        maker.onBothFlagAll(kFog);      // a refresh asked for every material of the body now pointed at
        maker.diff();
        gPortParDlRun = false;
        assert(maker.mMaterialNum >= 10);
        assert(sMakerGrown == 1);
        for (u16 i = 0; i < 10; i++) {
            assert(bee.list(i)->mSize > 0);                                   // none left out, the tenth included
            assert(bee.list(i)->mSize <= bee.list(i)->mMaxSize);              // none past its buffer
            assert(Holds(bee.list(i), i < 2 ? (kFog | kTwoTex) : kFog));      // (materials 0 and 1 carry Mario's buffer flags: 0x60 > 0x40, grown)
        }
        assert(sFatal == 0 && sGrown == 2);
        // back to the normal body: nothing changes, nothing grows again
        SET_MODEL(maker, normal.model());
        maker.onBothFlagAll(kFog);
        maker.diff();
        assert(sMakerGrown == 1 && sGrown == 2 && sFatal == 0);
        assert(Holds(normal.list(0), kFog | kTwoTex) && Holds(normal.list(8), kFog));
        printf("dl_maker_growth %s: ok\n", mode);
        return 0;
    }
    if (strcmp(mode, "regrow") == 0) {
        SET_MODEL(maker, bee.model());
        maker.onBothFlagAll(kFog);
        maker.diff();
        J3DDisplayListObj* o = bee.list(0);
        assert(o->mSize == 0x60 && o->mMaxSize >= 0x60 && Holds(o, kFog | kTwoTex));
        void* const p0 = o->mpDisplayList[0];
        const int grown = sGrown;
        maker.diff();  // the same lists again: unchanged, kept, no new growth
        assert(sGrown == grown && o->mpDisplayList[0] == p0 && o->mSize == 0x60);
        printf("dl_maker_growth regrow: ok\n");
        return 0;
    }
    printf("unknown mode\n");
    return 2;
}
