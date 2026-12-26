// GXV_MOVIE_RETRY: the game's own movie player (THPSimplePlayerWrapper.cpp) on a drive that fails. Built and run by tools/test_movie_read_retry.sh.
// Every turn is the scene's: control() (retry + nerve), then decode() and drawCurrentFrame(), until the last frame has been shown, the player gives up,
// or 6000 turns (100 s) have gone: a movie that hangs.
#include "Game/Screen/THPSimplePlayerWrapper.hpp"
#include <JSystem/JAudio2/JASAiCtrl.hpp>
#include <JSystem/JKernel/JKRHeap.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" int port_movie_given_up(void);
void* operator new[](size_t n, int) { return calloc(1, n + 64); }
void* operator new(size_t n, int) { return calloc(1, n + 64); }

static std::vector<unsigned char> sFile;
static int sReads, sFailFrom, sFailN;  // reads number sFailFrom .. sFailFrom + sFailN - 1 fail
static bool sOverrun;
static struct { DVDFileInfo* f; void* a; s32 len, off; DVDCallback cb; bool busy; } sReq;
static const int kFrames = 100, kBuf = 256;

extern "C" {
BOOL DVDOpen(const char*, DVDFileInfo*) { return TRUE; }
BOOL DVDClose(DVDFileInfo*) { return TRUE; }
s32 DVDCancel(DVDCommandBlock*) { sReq.busy = false; return 0; }
BOOL DVDReadAsyncPrio(DVDFileInfo* f, void* a, s32 len, s32 off, DVDCallback cb, s32) { sReq = {f, a, len, off, cb, true}; return TRUE; }
BOOL OSDisableInterrupts(void) { return TRUE; }
BOOL OSEnableInterrupts(void) { return TRUE; }
BOOL OSRestoreInterrupts(BOOL v) { return v; }
void DCFlushRange(void*, u32) {}
void DCInvalidateRange(void*, u32) {}
void LCEnable(void) {}
void LCDisable(void) {}
BOOL THPInit(void) { return TRUE; }
s32 THPVideoDecode(void*, void*, void*, void*, void*) { return 0; }
u32 THPAudioDecode(s16*, u8*, s32) { return 0; }
void THPGXRestore(void) {}
void THPGXYuv2RgbSetup(GXRenderModeObj*) {}
void THPGXYuv2RgbDraw(u8*, u8*, u8*, s16, s16, s16, s16, s16, s16) {}
u8 SCGetSoundMode(void) { return 1; }
void port_thp_frame_size(u32) {}
void port_thp_held_skip_hint(int) {}
int port_thp_last_decode_held(void) { return 0; }
void port_thp_movie_closed(void) {}
void port_thp_no_frame(void) {}
void port_thp_ring_note(int, int, int) {}
void port_log_summary(const char*, ...) {}
void port_log(const char*, ...) {}
}
void JASDriver::registerMixCallback(MixCallback, JASMixMode) {}
namespace MR {
void zeroMemory(void* p, u32 n) { memset(p, 0, n); }
bool isFirstStep(const NerveExecutor* e) { return e->getNerveStep() == 0; }
}

static void drive() {  // one read a turn, in the drive's own time
    if (!sReq.busy) return;
    auto r = sReq;
    sReq.busy = false;
    const int n = sReads++;
    if (n >= sFailFrom && n < sFailFrom + sFailN) { r.cb(-1, r.f); return; }
    if (r.len > kBuf) { sOverrun = true; r.len = kBuf; }
    const int have = r.off < 0 || r.off >= (int)sFile.size() ? 0 : (int)sFile.size() - r.off;
    memset(r.a, 0, r.len);  // (past the end: zeros, as platform/src/dvd/dvd.cpp)
    memcpy(r.a, sFile.data() + (have ? r.off : 0), have < r.len ? have : r.len);
    r.cb(r.len, r.f);
}
static void put(size_t at, u32 v) { memcpy(&sFile[at], &v, 4); }
static void makeFile() {
    sFile.assign(128 + kFrames * kBuf, 0);
    THPHeader h{};
    memcpy(h.magic, "THP", 4);
    h.version = 0x11000; h.bufSize = kBuf; h.frameRate = 59.94f; h.numFrames = kFrames; h.firstFrameSize = kBuf; h.compInfoDataOffsets = 64; h.movieDataOffsets = 128;
    memcpy(&sFile[0], &h, sizeof h);
    put(64, 1);                                   // one component,
    memset(&sFile[68], 0xFF, 16); sFile[68] = 0;  // a picture
    put(84, 16); put(88, 16);
    for (int i = 0; i < kFrames; ++i) { put(128 + i * kBuf, kBuf); put(128 + i * kBuf + 8, 32); }
}
enum { kEnded, kGaveUp, kHung };
static const char* const kName[] = {"ends", "is given up", "HANGS"};
static int play(int failFrom, int failN, int* turnsOut) {
    sReads = 0; sFailFrom = failFrom; sFailN = failN; sReq.busy = false; sOverrun = false;
    auto* p = new THPSimplePlayerWrapper("t");
    p->init(0);
    p->portRetryReset();
    p->open("/m.thp");
    static unsigned char buf[1 << 20];
    int state = 0, result = kHung, turn = 0;
    for (; turn < 6000 && result == kHung; ++turn) {
        p->portRetryRead();
        p->updateNerve();
        drive();
        if (port_movie_given_up()) { result = kGaveUp; break; }
        if (state == 0 && p->_9) { p->setBuffer(buf); p->preLoad(0); state = 1; }
        else if (state == 1 && !p->isPreLoading()) state = 2;
        else if (state == 2) {
            p->decode(0);
            if (p->drawCurrentFrame(nullptr, 0, 0, 0, 0) + 1 == p->getTotalFrame()) result = kEnded;
        }
    }
    *turnsOut = turn;
    p->loadStop();
    if (p->mOpen && !p->close()) { std::printf("the player did not close\n"); std::exit(1); }
    p->quit();
    return result;
}
int main(int, char** argv) {
    const bool on = std::strcmp(argv[1], "on") == 0;
    int bad = 0;
    setvbuf(stdout, nullptr, _IONBF, 0);
    auto check = [&](const char* what, int from, int n, int wantOn, int wantOff) {
        int turns = 0;
        const int r = play(from, n, &turns), want = on ? wantOn : wantOff;
        std::printf("%s GXV_MOVIE_RETRY=%d: %-42s %s after %d turns%s%s\n", r == want ? "ok  " : "FAIL", on, what, kName[r], turns, sOverrun ? ", a read past its buffer" : "", r == want ? "" : " (not expected)");
        bad += r != want || (on && sOverrun);
    };
    makeFile();
    check("no failure", 0, 0, kEnded, kEnded);
    check("one read fails in the middle", 50, 1, kEnded, kHung);
    check("five in a row", 50, 5, kEnded, kHung);
    check("a sector that never reads", 50, 1 << 20, kGaveUp, kHung);
    check("the header's read fails once", 0, 1, kEnded, kHung);
    check("a read before the first picture fails", 8, 1, kEnded, kHung);
    check("... for good", 8, 1 << 20, kGaveUp, kHung);
    check("no failure after a movie given up", 0, 0, kEnded, kEnded);
    sFile.resize(128 + 40 * kBuf);
    check("a file cut short at frame 40", 0, 0, kGaveUp, kEnded);
    sFile.clear();
    sFile.shrink_to_fit(); sFile.reserve(1);
    check("an empty file", 0, 0, kGaveUp, kHung);
    makeFile();
    put(128 + 60 * kBuf, 0x7FFFFF00);
    check("a frame that names an impossible size", 0, 0, kGaveUp, kEnded);
    return bad != 0;
}
