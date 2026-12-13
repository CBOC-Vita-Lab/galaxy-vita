#pragma once

#include "JSystem/JAudio2/JASCallback.hpp"

typedef s32 (*DriverCallback)(void*);

namespace JASDriver {
    extern JASCallbackMgr sDspSyncCallback;
    extern JASCallbackMgr sSubFrameCallback;
    extern JASCallbackMgr sUpdateDacCallback;
    extern u16 MAX_MIXERLEVEL;
    extern u32 JAS_SYSTEM_OUTPUT_MODE;

    void setDSPLevel(f32);
    inline u16 getChannelLevel_dsp() {
        return MAX_MIXERLEVEL;
    }
    f32 getChannelLevel();
    f32 getDSPLevel();
    void setOutputMode(u32);
    inline u32 getOutputMode() {
        return JAS_SYSTEM_OUTPUT_MODE;
    }
    void waitSubFrame();
    int rejectCallback(DriverCallback, void*);
    bool registerDspSyncCallback(DriverCallback, void*);
    bool registerSubFrameCallback(DriverCallback, void*);
    void subframeCallback();
    void DSPSyncCallback();
    void updateDacCallback();
};  // namespace JASDriver

inline void JAISetOutputMode(u32 mode) {
    JASDriver::setOutputMode(mode);
}
