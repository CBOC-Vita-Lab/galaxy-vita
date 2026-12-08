#include "JSystem/JAudio2/JASCallback.hpp"
#include "JSystem/JAudio2/JASTrack.hpp"
#include "JSystem/JAudio2/JASCriticalSection.hpp"

bool JASCallbackMgr::regist(JASCallback* pCallback, void* pArgument) {
    JASCriticalSection criticalSection;
    for (s32 i = 0; i < JASCALLBACK_MAX_CALLBACKS; i++) {
        if (mCallbacks[i].mCallback == nullptr) {
            mCallbacks[i].mCallback = pCallback;
            mCallbacks[i].mArg = pArgument;
            if (pCallback != nullptr) {
                mActiveMask |= (1u << i);
            }
            return true;
        }
    }

    return false;
}

s32 JASCallbackMgr::reject(JASCallback* pCallback, void* pArgument) {
    s32 rejectNum = 0;
    JASCriticalSection criticalSection;
    if (pCallback == nullptr) {
        for (s32 i = 0; i < JASCALLBACK_MAX_CALLBACKS; i++) {
            if (mCallbacks[i].mCallback == nullptr && mCallbacks[i].mArg == pArgument) {
                mCallbacks[i].mArg = nullptr;
                rejectNum++;
            }
        }
        return rejectNum;
    }

    u32 mask = mActiveMask;
    while (mask) {
        s32 i = __builtin_ctz(mask);
        mask &= mask - 1;
        if (mCallbacks[i].mCallback == pCallback && mCallbacks[i].mArg == pArgument) {
            mCallbacks[i].mCallback = nullptr;
            mCallbacks[i].mArg = nullptr;
            mActiveMask &= ~(1u << i);
            rejectNum++;
        }
    }

    return rejectNum;
}

void JASCallbackMgr::callback() {
    u32 remaining = ~0u;
    for (;;) {
        u32 pending = mActiveMask & remaining;
        if (pending == 0) {
            break;
        }
        s32 i = __builtin_ctz(pending);
        remaining = (i == 31) ? 0u : (~0u << (i + 1));
        if (mCallbacks[i].mCallback != nullptr) {
            s32 result = mCallbacks[i].mCallback(mCallbacks[i].mArg);
            if (result < 0) {
                JASCriticalSection criticalSection;
                mCallbacks[i].mCallback = nullptr;
                mCallbacks[i].mArg = nullptr;
                mActiveMask &= ~(1u << i);
            }
        }
    }
}
