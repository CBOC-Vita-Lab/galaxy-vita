#include "JSystem/JUtility/JUTNameTab.hpp"
#include <cstring>
#ifdef TARGET_PC
#include <atomic>
#include <cstdint>
#if defined(__vita__)
extern "C" int port_on_frame_thread(void);
#else
extern "C" __attribute__((weak)) int port_on_frame_thread(void) {
    return 0;
}
#endif
namespace {
    std::atomic< u32 > sNameTabGen{1};

    struct NameTabSlot {
        const JUTNameTab* tab;
        const char* namePtr;
        const ResNTAB* res;
        u32 gen;
        u16 nameNum;
        s32 idx;
    };
    enum { kNameTabSlots = 512 };
    NameTabSlot sNameTabMemo[kNameTabSlots];

    inline u32 nameTabSlot(const JUTNameTab* tab, const char* namePtr) {
        const u32 a = static_cast< u32 >(reinterpret_cast< uintptr_t >(tab) >> 3) * 0x9E3779B1u;
        const u32 b = static_cast< u32 >(reinterpret_cast< uintptr_t >(namePtr)) * 0x85EBCA6Bu;
        return ((a ^ b) * 0xC2B2AE35u) >> 23;  // 9 bits
    }
}  // namespace
#endif

JUTNameTab::JUTNameTab() {
    setResource(nullptr);
}

JUTNameTab::JUTNameTab(const ResNTAB* pNameTable) {
    setResource(pNameTable);
}

JUTNameTab::~JUTNameTab() {
#ifdef TARGET_PC
    sNameTabGen.fetch_add(1, std::memory_order_seq_cst);
#endif
}

void JUTNameTab::setResource(const ResNTAB* pNameTable) {
    mResource = pNameTable;

    if (pNameTable != nullptr) {
        mNameNum = pNameTable->mEntryNum;
        mStrData = reinterpret_cast< const char* >(pNameTable->mEntries + mNameNum);
    } else {
        mNameNum = 0;
        mStrData = nullptr;
    }
#ifdef TARGET_PC
    sNameTabGen.fetch_add(1, std::memory_order_seq_cst);
#endif
}

s32 JUTNameTab::getIndex(const char* pName) const {
#ifdef TARGET_PC
    if (pName != nullptr && mResource != nullptr && mNameNum > 0 && port_on_frame_thread()) {
        const u32 gen = sNameTabGen.load(std::memory_order_acquire);
        NameTabSlot& slot = sNameTabMemo[nameTabSlot(this, pName)];
        if (slot.gen == gen && slot.tab == this && slot.res == mResource && slot.nameNum == mNameNum && slot.namePtr == pName &&
            slot.idx >= 0 && static_cast< u32 >(slot.idx) < mNameNum &&
            strcmp(getName(static_cast< u16 >(slot.idx)), pName) == 0) {
            return slot.idx;
        }
        const ResNTAB::Entry* pEntry = mResource->mEntries;
        u16 keyCode = calcKeyCode(pName);
        for (u16 i = 0; i < mNameNum; i++) {
            if (pEntry->mKeyCode == keyCode && strcmp((mResource->mEntries[i].mOffs + reinterpret_cast< const char* >(mResource)), pName) == 0) {
                slot.tab = this;
                slot.namePtr = pName;
                slot.res = mResource;
                slot.gen = gen;
                slot.nameNum = mNameNum;
                slot.idx = static_cast< s32 >(i);
                return i;
            }
            pEntry++;
        }
        return -1;
    }
#endif
    const ResNTAB::Entry* pEntry = mResource->mEntries;
    u16 keyCode = calcKeyCode(pName);

    for (u16 i = 0; i < mNameNum; i++) {
        if (pEntry->mKeyCode == keyCode && strcmp((mResource->mEntries[i].mOffs + reinterpret_cast< const char* >(mResource)), pName) == 0) {
            return i;
        }
        pEntry++;
    }

    return -1;
}

const char* JUTNameTab::getName(u16 index) const {
    if (index < mNameNum) {
        return reinterpret_cast< const char* >(mResource) + mResource->mEntries[index].mOffs;
    }

    return nullptr;
}

u16 JUTNameTab::calcKeyCode(const char* pName) const {
    u32 keyCode = 0;
    while (*pName) {
        keyCode = (keyCode * 3) + *pName++;
    }
    return keyCode;
}
