#include "Game/Util/JMapInfo.hpp"
#include "Game/Util/StringUtil.hpp"
#include <JSystem/JGadget/hashcode.hpp>
#ifdef TARGET_PC
#include <atomic>
#include <cstdint>
extern "C" void port_irq_poll(void);
#if defined(__vita__)
extern "C" int port_on_frame_thread(void);
#else
extern "C" __attribute__((weak)) int port_on_frame_thread(void) {
    return 0;
}
#endif
namespace {
    std::atomic< u32 > sJMapGen{1};

    struct JMapSearchSlot {
        const JMapData* data;
        s32 nFields;
        u32 hash;
        u32 gen;
        s32 idx;
    };
    enum { kJMapSearchSlots = 512 };
    JMapSearchSlot sJMapSearchMemo[kJMapSearchSlots];

    inline u32 jmapSearchSlot(const JMapData* data, u32 hash) {
        const u32 a = static_cast< u32 >(reinterpret_cast< uintptr_t >(data) >> 3) * 0x9E3779B1u;
        return ((a ^ (hash * 0x85EBCA6Bu)) * 0xC2B2AE35u) >> 23;  // 9 bits
    }
}  // namespace
#endif

JMapInfo::JMapInfo() {
    mData = nullptr;
    mName = "Undifined";
}

JMapInfo::~JMapInfo() {
#ifdef TARGET_PC
    if (mData != nullptr) {
        sJMapGen.fetch_add(1, std::memory_order_seq_cst);
    }
#endif
}

bool JMapInfo::attach(const void* pData) {
    if (pData == nullptr) {
        return false;
    }
    mData = static_cast< const JMapData* >(pData);
#ifdef TARGET_PC
    sJMapGen.fetch_add(1, std::memory_order_seq_cst);
#endif
    return true;
}

void JMapInfo::setName(const char* pName) {
    mName = pName;
}

const char* JMapInfo::getName() const {
    return mName;
}

s32 JMapInfo::searchItemInfo(const char* pKey) const {
    if (!dataExists()) {
        return -1;
    }

    s32 nFields = getNumFields();
    u32 hash = JGadget::getHashCode(pKey);

#ifdef TARGET_PC
    // (cpu31) a table of at most 4 fields is scanned faster than the memo is consulted (cross-unit frame-thread check, acquire barrier,
    // slot hash, five compares): the memo is a pure cache of the same linear scan, so the result is identical either way.
    if (nFields > 4 && port_on_frame_thread()) {
        const JMapData* const data = mData;
        const u32 gen = sJMapGen.load(std::memory_order_acquire);
        JMapSearchSlot& slot = sJMapSearchMemo[jmapSearchSlot(data, hash)];
        if (slot.gen == gen && slot.data == data && slot.nFields == nFields && slot.hash == hash &&
            (slot.idx < 0 || (slot.idx < nFields && data->mItems[slot.idx].mHash == hash))) {
            return slot.idx;
        }
        s32 found = -1;
        for (int i = 0; i < nFields; ++i) {
            if (data->mItems[i].mHash == hash) {
                found = i;
                break;
            }
        }
        slot.data = data;
        slot.nFields = nFields;
        slot.hash = hash;
        slot.gen = gen;
        slot.idx = found;
        return found;
    }
#endif

    for (int i = 0; i < nFields; ++i) {
        if (mData->mItems[i].mHash == hash) {
            return i;
        }
    }

    return -1;
}

s32 JMapInfo::getValueType(const char* pItem) const {
    s32 itemId = searchItemInfo(pItem);

    if (itemId < 0) {
        return JMAP_VALUE_TYPE_NULL;
    }
    return mData->mItems[itemId].mType;
}

bool JMapInfo::getValueFast(int entryIndex, int itemIndex, const char** pValueOut) const {
    const JMapItem* item = &mData->mItems[itemIndex];
    const char* valuePtr = getEntryAddress(mData, mData->mDataOffset, entryIndex) + item->mOffsData;

    switch (item->mType) {
    case JMAP_VALUE_TYPE_STRING_PTR:
        const char* pStringTable;
        pStringTable = getEntryAddress(mData, mData->mDataOffset, getNumEntries());
        *pValueOut = pStringTable + readJMapScalar<u32>(valuePtr);
        break;
    default:
        *pValueOut = valuePtr;
        break;
    }

    return true;
}

bool JMapInfo::getValueFast(int entryIndex, int itemIndex, u32* pValueOut) const {
    const JMapItem* item = &mData->mItems[itemIndex];
    const char* valuePtr = getEntryAddress(mData, mData->mDataOffset, entryIndex) + item->mOffsData;

    u32 rawValue;
    switch (item->mType) {
    case JMAP_VALUE_TYPE_LONG:
    case JMAP_VALUE_TYPE_LONG_2:
        rawValue = readJMapScalar<u32>(valuePtr);
        break;
    case JMAP_VALUE_TYPE_SHORT:
        rawValue = readJMapScalar<u16>(valuePtr);
        break;
    case JMAP_VALUE_TYPE_BYTE:
        rawValue = *reinterpret_cast< const u8* >(valuePtr);
        break;
    default:
        return false;
    }

    *pValueOut = (rawValue & item->mMask) >> item->mShift;
    return true;
}

bool JMapInfo::getValueFast(int entryIndex, int itemIndex, s32* pValueOut) const {
    const JMapItem* item = &mData->mItems[itemIndex];
    if (item->mShift != 0) {
        goto FAIL;
    }
    const char* valuePtr;
    valuePtr = getEntryAddress(mData, mData->mDataOffset, entryIndex) + item->mOffsData;

    switch (item->mType) {
    case JMAP_VALUE_TYPE_LONG:
        if (item->mMask == 0xffffffff) {
            *pValueOut = readJMapScalar<s32>(valuePtr);
            break;
        }
        goto FAIL;
    case JMAP_VALUE_TYPE_SHORT:
        if (item->mMask == 0xffff) {
            *pValueOut = readJMapScalar<s16>(valuePtr);
            break;
        }
        goto FAIL;
    case JMAP_VALUE_TYPE_BYTE:
        if (item->mMask == 0xff) {
            *pValueOut = *reinterpret_cast< const s8* >(valuePtr);
            break;
        }
        goto FAIL;
    default:
        goto FAIL;
    }
    return true;
FAIL:
    return false;
}

JMapInfoIter MR::findJMapInfoElementNoCase(const JMapInfo* pInfo, const char* key, const char* searchValue, int startIndex) {
    int entryIndex = startIndex;
    const char* value;
#ifdef TARGET_PC
    // The key is the same for every entry: find its column once (getValue hashes the key and walks the columns again for each
    // entry), and let interrupts in now and then: an effect lookup in a long table is several milliseconds of work with no
    // other safe point in it, and the sound waits for those.
    const s32 itemIndex = pInfo->searchItemInfo(key);
    if (itemIndex < 0) {
        return pInfo->end();
    }
    value = nullptr;
    const int numEntries = pInfo->getNumEntries();
    while (entryIndex < numEntries) {
        pInfo->getValueFast(entryIndex, itemIndex, &value);
        if (value != nullptr && MR::isEqualStringCase(value, searchValue)) {
            return JMapInfoIter(pInfo, entryIndex);
        }
        if ((entryIndex & 31) == 31) {
            port_irq_poll();
        }
        entryIndex++;
    }
    return pInfo->end();
#endif
    while (entryIndex < pInfo->getNumEntries()) {
        pInfo->getValue< const char* >(entryIndex, key, &value);
        if (MR::isEqualStringCase(value, searchValue)) {
            return JMapInfoIter(pInfo, entryIndex);
        }
        entryIndex++;
    }
    return pInfo->end();
}

JMapInfoIter JMapInfo::findElementBinary(const char* key, const char* value) const {
    int low = 0;
    int high = getNumEntries();
    if (high <= 0) return end();
    const s32 column = searchItemInfo(key);
    if (column < 0 || !canSearchJMapField(mData->mItems[column], value)) return end();
    while (low < high) {
        int mid = low + (high - low) / 2;
        const char* nextVal;
        if (!getValueFast(mid, column, &nextVal)) return end();
        int comparison = strcmp(nextVal, value);
        if (comparison == 0) {
            return JMapInfoIter(this, mid);
        } else if (comparison < 0) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return end();
}
