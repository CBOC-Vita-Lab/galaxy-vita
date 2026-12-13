#include <cassert>
#include <cmath>
#include <cstring>
#include <strings.h>
#include <vector>

class J3DFrameCtrl {
public:
    enum { EMode_LOOP = 1 };
    float rate = 1, frame = 0, end = 10, loop = 0;
    int attr = 0;
    float getRate() const { return rate; }
    float getFrame() const { return frame; }
    float getEnd() const { return end; }
    float getLoop() const { return loop; }
    int getAttribute() const { return attr; }
};
class XanimePlayer {
public:
    struct State { bool blocked = false; bool checkState(int) const { return blocked; } } _24[1];
    int _54 = 0;
    J3DFrameCtrl fc;
    const char* current = nullptr;
    bool terminated = false;
    J3DFrameCtrl* getFrameCtrl() { return &fc; }
    const J3DFrameCtrl* getFrameCtrl() const { return &fc; }
    const char* getCurrentBckName() const { return current; }
    bool isTerminate(const char*) const { return terminated; }
    bool checkPass(float f) const { return (fc.frame - fc.rate <= f && f <= fc.frame); }
};
class SyncBckEffectInfo {
public:
    float mStartFrame = 2, mEndFrame = 8;
    bool mContinueAnimEnd = false, deleteFrame = true;
    std::vector<const char*> names;
    bool isRegisteredBck(const char* n) const {
        if (!n) return false;
        for (auto* s : names) if (::strcasecmp(n, s) == 0) return true;
        return false;
    }
};
namespace MR {
inline bool isNearZero(float f) { return std::fabs(f) < 0.0001f; }
namespace Effect { inline bool isExistSyncBckDeleteFrame(const SyncBckEffectInfo* p) { return p->deleteFrame; } }
}
#include "Game/Effect/SyncBckEffectChecker.hpp"
#include "../decomp/src/Game/Effect/SyncBckEffectChecker.cpp"

static bool oldCreate(const SyncBckEffectChecker& c, const SyncBckEffectInfo& p) {
    if (!p.isRegisteredBck(c.mCurrentBckName)) return false;
    if (c.mIsReset && c.mPlayer->fc.rate != 0 && MR::isNearZero(p.mStartFrame + c.mPlayer->fc.rate - c.mPlayer->fc.frame)) return true;
    return c.checkPass(p.mStartFrame);
}
static bool oldDelete(const SyncBckEffectChecker& c, const SyncBckEffectInfo& p) {
    if (!p.isRegisteredBck(c.mCurrentBckName)) {
        if (p.mContinueAnimEnd) {
            const char* n = c.mPlayer->getCurrentBckName();
            if (!n) return false;
            if (!p.isRegisteredBck(n)) return c.mPlayer->isTerminate(n);
        } else return c.mCurrentBckName != c.mPrevBckName;
    }
    return MR::Effect::isExistSyncBckDeleteFrame(&p) && c.checkPass(p.mEndFrame);
}
int main() {
    const char* names[] = {nullptr, "walk", "run", "Walk"};
    for (int mode = 0; mode < 4; ++mode) for (int reg = 0; reg < 2; ++reg)
    for (int cont = 0; cont < 2; ++cont) for (int rate = 0; rate < 3; ++rate)
    for (int blocked = 0; blocked < 2; ++blocked) for (int reset = 0; reset < 2; ++reset) {
        XanimePlayer player;
        player.current = names[mode]; player._24[0].blocked = blocked;
        player.fc.rate = rate == 0 ? 0 : rate == 1 ? 1 : -1;
        player.fc.frame = mode == 2 ? 8 : mode == 3 ? 1 : 3;
        player.fc.attr = mode == 3 ? J3DFrameCtrl::EMode_LOOP : 0;
        player.terminated = mode & 1;
        SyncBckEffectInfo info;
        info.mContinueAnimEnd = cont; info.mEndFrame = mode == 2 ? 3 : 8;
        if (reg) info.names.push_back("walk");
        SyncBckEffectChecker c(&player);
        if (reset) c.reset();
        c.updateBefore();
        for (const char* live : names) for (bool hasEnd : {false, true}) for (int prev = 0; prev < 3; ++prev) {
            player.current = live;
            info.deleteFrame = hasEnd;
            c.mPrevBckName = names[prev];
            c.mPrevFrame = prev == 2 ? 9 : 1;
            assert(c.isCreate(&info, true) == oldCreate(c, info));
            assert(c.isCreate(&info, false) == info.isRegisteredBck(c.mCurrentBckName));
            assert(c.isDelete(&info) == oldDelete(c, info));
            if (info.isRegisteredBck(c.mCurrentBckName))
                assert(c.isCreateRegistered(&info) == oldCreate(c, info));
            else
                assert(c.isDeleteUnregistered(&info) == oldDelete(c, info));
        }
        c.updateAfter();
        assert(c.mPrevBckName == c.mCurrentBckName);
    }
}
