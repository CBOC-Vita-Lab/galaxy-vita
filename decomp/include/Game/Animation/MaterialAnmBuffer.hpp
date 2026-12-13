#pragma once

#include <revolution/types.h>

class J3DAnmColorKey;
class J3DAnmTexPattern;
class J3DAnmTextureSRTKey;
class J3DAnmTevRegKey;
class J3DMaterialAnm;
class J3DModelData;
class ResourceHolder;

class MaterialAnmBuffer {
public:
    MaterialAnmBuffer(const ResourceHolder*, J3DModelData*, bool);

    u32 getDiffFlag(s32) const;
    u16 getAllocMaterialAnmNum(J3DModelData*, bool) const;
    void searchUpdateMaterialID(const ResourceHolder*, J3DModelData*);
    void setDiffFlag(const ResourceHolder*);
    u16 getDifferedMaterialNum(const J3DModelData*) const;
    void attachMaterialAnmBuffer(J3DModelData*, bool);

    /* 0x00 */ J3DMaterialAnm* _0;
    /* 0x04 */ u32* _4;
#ifdef TARGET_PC
    // the number of entries of _4: the material count of the model it was built for. One buffer serves every body of a player
    // (the bee body has one more material than the normal one), so getDiffFlag is asked for numbers beyond it.
    /* 0x08 */ u32 mFlagNum;
#endif
};

namespace MR {
    void onDiffFlagBpk(u32* pFlags, const J3DAnmColorKey* pAnm, const char* pName);
    void offDiffFlagBpk(u32* pFlags, const J3DAnmColorKey* pAnm, const char* pName);
    void onDiffFlagBtp(u32* pFlags, const J3DAnmTexPattern* pAnm, const char* pName);
    void offDiffFlagBtp(u32* pFlags, const J3DAnmTexPattern* pAnm, const char* pName);
    void onDiffFlagBtk(u32* pFlags, const J3DAnmTextureSRTKey* pAnm, const char* pName);
    void offDiffFlagBtk(u32* pFlags, const J3DAnmTextureSRTKey* pAnm, const char* pName);
    void onDiffFlagBrk(u32* pFlags, const J3DAnmTevRegKey* pAnm, const char* pName);
    void offDiffFlagBrk(u32* pFlags, const J3DAnmTevRegKey* pAnm, const char* pName);
}  // namespace MR
