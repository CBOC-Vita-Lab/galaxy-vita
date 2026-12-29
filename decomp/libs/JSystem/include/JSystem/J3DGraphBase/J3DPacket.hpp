#pragma once

#include "Inline.hpp"

#include "JSystem/J3DGraphBase/J3DSys.hpp"
#include <revolution.h>
#include <stdint.h>

class J3DMatPacket;
class J3DDrawBuffer;
class J3DMaterial;
class J3DMaterialAnm;
class J3DModel;
class J3DMtxBuffer;
class J3DShape;
class J3DTexMtx;
class J3DTexMtxObj;
class J3DTexture;

enum J3DDiffFlag {
    J3DDiffFlag_MatColor = 0x1,
    J3DDiffFlag_ColorChan = 0x2,
    J3DDiffFlag_AmbColor = 0x4,
    J3DDiffFlag_TexGen = 0x1000,
    J3DDiffFlag_TevReg = 0x1000000,
    J3DDiffFlag_KonstColor = 0x2000000,  // is this right?
    J3DDiffFlag_TexCoordScale = 0x4000000,
    J3DDiffFlag_TevStageIndirect = 0x8000000,
    J3DDiffFlag_Fog = 0x10000000,
    J3DDiffFlag_Blend = 0x20000000,
    J3DDiffFlag_Unk40000000 = 0x40000000,
    J3DDiffFlag_Changed = 0x80000000,
};

inline u32 getDiffFlag_TexNoNum(u32 diffFlags) {
    return (diffFlags & 0xf0000) >> 0x10;
}

inline u32 getDiffFlag_LightObjNum(u32 diffFlags) {
    return (diffFlags & 0xf0) >> 4;
}

inline u32 getDiffFlag_TexGenNum(u32 diffFlags) {
    return (diffFlags & 0xf00) >> 8;
}

inline int calcDifferedBufferSize_TexMtxSize(u32 param_1) {
    return param_1 * 0x35;
}

inline int calcDifferedBufferSize_TexGenSize(u32 param_1) {
    return param_1 * 0x3d + 10;
}

inline int calcDifferedBufferSize_TexNoSize(u32 param_1) {
    return param_1 * 0x37;
}

inline u32 calcDifferedBufferSize_TexNoAndTexCoordScaleSize(u32 param_1) {
    u32 res = param_1 * 0x37;
    res += ((param_1 + 1) >> 1) * 0x37;
    return res;
}

inline u32 getDiffFlag_TevStageNum(u32 diffFlags) {
    return (diffFlags & 0xf00000) >> 0x14;
}

inline int calcDifferedBufferSize_TevStageSize(u32 param_1) {
    return param_1 * 10;
}

inline int calcDifferedBufferSize_TevStageDirectSize(u32 param_1) {
    return param_1 * 5;
}

class J3DDisplayListObj {
public:
    J3DDisplayListObj() {
        mpDisplayList[0] = nullptr;
        mpDisplayList[1] = nullptr;
        mSize = 0;
        mMaxSize = 0;
        mOwnMask = 0;
#ifdef TARGET_PC
        mPortVer = 0;
        mPortKinds = 0;
#endif
    }

    J3DDisplayListObj(const J3DDisplayListObj&) = delete;
    J3DDisplayListObj& operator=(const J3DDisplayListObj&) = delete;

    ~J3DDisplayListObj() {
        freeOwnedDL();
    }

    void freeOwnedDL() {
        if ((mOwnMask & 2) != 0 && mpDisplayList[1] != nullptr && mpDisplayList[1] != mpDisplayList[0]) {
            delete[] static_cast< char* >(mpDisplayList[1]);
        }
        if ((mOwnMask & 1) != 0 && mpDisplayList[0] != nullptr) {
            delete[] static_cast< char* >(mpDisplayList[0]);
        }
        mpDisplayList[0] = nullptr;
        mpDisplayList[1] = nullptr;
        mOwnMask = 0;
    }

    J3DError newDisplayList(u32);
    J3DError newSingleDisplayList(u32);
    int single_To_Double();
    void setSingleDisplayList(void*, u32);
    void swapBuffer();
    void callDL() const;
    void beginDL();
    u32 endDL();
    void beginPatch();
    u32 endPatch();
#ifdef TARGET_PC
    // (GXV_J3D_DIFFKEEP, J3DPacket.cpp) beginDL / endDL for J3DMaterial::diff: the list is made aside and stored, in the other buffer,
    // only when its bytes differ from the current one's.
    void beginDiffDL();
    u32 endDiffDL();
    void portRegrow(u32 newMax);  // (endDiffDL: a differed list longer than its buffer: both buffers made larger)
#endif

    u8* getDisplayList(int idx) {
        return (u8*)mpDisplayList[idx];
    }
    u32 getDisplayListSize() {
        return mSize;
    }

    static GDLObj sGDLObj;
    static s32 sInterruptFlag;

    /* 0x0 */ void* mpDisplayList[2];
    /* 0x8 */ u32 mSize;
    /* 0xC */ u32 mMaxSize;
    /* 0x10 */ u8 mOwnMask;
#ifdef TARGET_PC
    // (GXV_J3DNATIVE, J3DPortNative.hpp) the list's version: bumped at every writer of its bytes (all go through this class), and the
    // kinds of the animation of the write that last made it (J3DMaterial::diff's flags). Relaxed atomics: a worker may write (GXV_PAR_DL).
    u32 mPortVer;
    u32 mPortKinds;
    void portBump(u32 kinds = 0) {
        __atomic_fetch_add(&mPortVer, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&mPortKinds, kinds, __ATOMIC_RELAXED);  // (the last write's)
    }
    // (j3n2, GXV_J3DNATIVE >= 1) after a list was made again in the other buffer (beginDL swapped): when its bytes are those of the
    // buffer that was current, the swap is undone (the current buffer, which nothing wrote, stays the one called: the same list, the same
    // address, the same version for the front end) and true is returned; otherwise false (the caller bumps). prevSize: the current list's size.
    bool portKeepIfSame(u32 prevSize);
#endif
};  // Size: 0x10 (0x18 with the port's fields)

class J3DPacket {
public:
    J3DPacket() {
        mpNextPacket = NULL;
        mpFirstChild = NULL;
        mpUserArea = NULL;
    }

    virtual int entry(J3DDrawBuffer*);
    virtual void draw();
    virtual ~J3DPacket() {
    }

    void addChildPacket(J3DPacket*);

    J3DPacket* getNextPacket() const {
        return mpNextPacket;
    }
    void setNextPacket(J3DPacket* i_packet) {
        mpNextPacket = i_packet;
    }

    void drawClear() {
        mpNextPacket = NULL;
        mpFirstChild = NULL;
    }

    void* getUserArea() const {
        return mpUserArea;
    }
    void setUserArea(uintptr_t area) {
        mpUserArea = (void*)area;
    }

public:
    /* 0x04 */ J3DPacket* mpNextPacket;
    /* 0x08 */ J3DPacket* mpFirstChild;
    /* 0x0C */ void* mpUserArea;
};  // Size: 0x10

class J3DDrawPacket : public J3DPacket {
public:
    J3DDrawPacket();
    ~J3DDrawPacket();
    J3DError newDisplayList(u32);
    J3DError newSingleDisplayList(u32);
    virtual void draw();

    J3DDisplayListObj* getDisplayListObj() {
        return mpDisplayListObj;
    }

    void setDisplayListObj(J3DDisplayListObj* pObj) {
        mpDisplayListObj = pObj;
    }

    bool isValidDisplayListObj() const {
        return mpDisplayListObj;
    }

    void beginPatch() {
        mpDisplayListObj->beginPatch();
    }

    void endPatch() {
        mpDisplayListObj->endPatch();
    }

    void callDL() const {
        mpDisplayListObj->callDL();
    }

    void beginDL() {
        mpDisplayListObj->beginDL();
    }

    void endDL() {
        mpDisplayListObj->endDL();
    }

    void* getDisplayList(int i) {
        return mpDisplayListObj->mpDisplayList[i];
    }
    u32 getDisplayListSize() const {
        return mpDisplayListObj->mSize;
    }

    enum {
        LOCKED = 0x01,
    };

    bool checkFlag(u32 flag) const {
        return (mFlags & flag) ? true : false;
    }
    inline void onFlag(u32 flag) {
        mFlags |= flag;
    }
    inline void offFlag(u32 flag) {
        mFlags &= ~flag;
    }
    void lock() {
        onFlag(LOCKED);
    }
    void unlock() {
        offFlag(LOCKED);
    }
    J3DTexMtxObj* getTexMtxObj() {
        return mpTexMtxObj;
    }
    bool isLocked() const {
        return checkFlag(1);
    }

public:
    /* 0x10 */ u32 mFlags;
    /* 0x14 */ char unk_0x14[0x20 - 0x14];
    /* 0x20 */ J3DDisplayListObj* mpDisplayListObj;
    /* 0x24 */ J3DTexMtxObj* mpTexMtxObj;
};  // Size: 0x28

class J3DShapePacket : public J3DDrawPacket {
public:
    J3DShapePacket();
    u32 calcDifferedBufferSize(u32);
    J3DError newDifferedDisplayList(u32);
    void prepareDraw() const;
    void drawFast();

    virtual ~J3DShapePacket();
    virtual void draw();

    void setShape(J3DShape* pShape) {
        mpShape = pShape;
    }

    void setModel(J3DModel* pModel) {
        mpModel = pModel;
    }

    void setMtxBuffer(J3DMtxBuffer* pMtxBuffer) {
        mpMtxBuffer = pMtxBuffer;
    }
    void setBaseMtxPtr(Mtx* pMtx) {
        mpBaseMtxPtr = pMtx;
    }

    J3DShape* getShape() const {
        return mpShape;
    }
    J3DModel* getModel() const {
        return mpModel;
    }
    Mtx* getBaseMtxPtr() const {
        return mpBaseMtxPtr;
    }

public:
    /* 0x28 */ J3DShape* mpShape;
    /* 0x2C */ J3DMtxBuffer* mpMtxBuffer;
    /* 0x30 */ Mtx* mpBaseMtxPtr;
    /* 0x34 */ u32 mDiffFlag;
    /* 0x38 */ J3DModel* mpModel;
};  // Size: 0x3C

class J3DMatPacket : public J3DDrawPacket {
public:
    J3DMatPacket();
    void addShapePacket(J3DShapePacket*);
    void beginDiff();
    void endDiff();
    bool isSame(J3DMatPacket*) const;

    J3DMaterial* getMaterial() const {
        return mpMaterial;
    }
    J3DShapePacket* getShapePacket() const {
        return mpShapePacket;
    }
    void setShapePacket(J3DShapePacket* packet) {
        mpShapePacket = packet;
    }

    void setMaterial(J3DMaterial* pMaterial) {
        mpMaterial = pMaterial;
    }

    void setTexture(J3DTexture* pTexture) {
        mpTexture = pTexture;
    }

    void setInitShapePacket(J3DShapePacket* packet) {
        mpInitShapePacket = packet;
    }
    void setMaterialID(u32 id) {
        mDiffFlag = id;
    }
    void setMaterialAnmID(J3DMaterialAnm* materialAnm) {
        mpMaterialAnm = materialAnm;
    }
    BOOL isChanged() {
        return mDiffFlag & J3DDiffFlag_Changed;
    }
    bool isEnabled_Diff() {
        return mpInitShapePacket->getDisplayListObj() != NULL;
    }

    virtual ~J3DMatPacket();
    virtual int entry(J3DDrawBuffer*);
    virtual void draw();

public:
    /* 0x28 */ J3DShapePacket* mpInitShapePacket;
    /* 0x2C */ J3DShapePacket* mpShapePacket;
    /* 0x30 */ J3DMaterial* mpMaterial;
    /* 0x34 */ u32 mDiffFlag;
    /* 0x38 */ J3DTexture* mpTexture;
    /* 0x3C */ J3DMaterialAnm* mpMaterialAnm;
};  // Size: 0x40

#ifdef TARGET_PC
// (1.3 port) The game-side cuts of the J3D state lists the draw pass sends (J3DPacket.cpp, Game/System/DrawBuffer.cpp; the analysis
// of a list: J3DPortDL.hpp). Each switch is read once.
bool J3DPortDiffKeepOn();  // GXV_J3D_DIFFKEEP (default 1)
bool J3DPortMatMergeOn();  // GXV_J3D_MATMERGE (default 1)
int J3DPortMatMergeMode();  // (2: on, and the bytes compared at every call)
bool J3DPortDiffSkipOn();  // GXV_J3D_DIFFSKIP (default 1)
u32 J3DPortPicture();      // the drawn picture's number (port_j3d_picture_begin, GameSystem::frameLoop)
// Counted on the game thread, logged every 300 pictures ("j3d lists:" line).
struct J3DPortListStats {
    u32 drawers;      // DrawBufferShapeDrawer::draw calls
    u32 matMerged;    // material lists sent merged with the first packet's differed list
    u32 diffSent;     // differed lists sent
    u32 diffSkipped;  // differed lists not sent (the same bytes as the last one, GXV_J3D_DIFFSKIP)
    u32 diffMerged;   // differed lists sent inside a merged list
    u32 mergeWrites;  // merged lists written (made again)
    u32 diffMade;     // differed lists made (J3DMaterial::diff)
    u32 diffKept;     // of them, the same bytes as the current buffer: not stored (GXV_J3D_DIFFKEEP)
    u32 mergeNoRoom;  // merged lists not made: no room in the heap
    u32 mergeWrong;   // (GXV_J3D_MATMERGE=2) lists found changed under an unchanged version
};
extern J3DPortListStats gJ3DPortListStats;
// GXV_STARBATCH (starbatch25, default 0; J3DPortSort.hpp, DrawBuffer.cpp portSortOrder): 1 = the packets of an opaque drawer are sent with the same
// differed list adjacent; 2 = verify (starbatch26): sent in the drawer's own order, then the planned order once more into the same recording, and the
// stream bytes of each packet's shape draw and the differed list in force are compared between the two passes. GXV_STARBATCH_MIN (default 4): fewest active packets
// of a stretch that are planned. Counted on the thread that draws, logged with the "j3d lists:" line ("starbatch:").
#include "J3DPortSort.hpp"
int J3DPortSortMode();
u32 J3DPortSortMin();
extern J3DPortSortStats gJ3DPortSortStats;
extern "C" void port_j3d_picture_begin(void);
#include <JSystem/J3DGraphBase/J3DPortNative.hpp>
#endif
