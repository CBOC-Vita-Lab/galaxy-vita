// GXV_SAVE_FAIL_GOON: what the game does after a save that failed: the game's own SaveDataHandleSequence.cpp and NANDErrorSequence.cpp against a card that answers
// `result`, a player who presses a button at every message and answers the questions as told. Built by tools/test_save_fail_goon.sh with -fno-access-control.
// Each case runs in a child: the original's end is an endless loop (SIGALRM reports it) or the call that ends the game.
#include "Game/Screen/SaveIcon.hpp"
#include "Game/Screen/SysInfoWindow.hpp"
#include "Game/System/GameSystemFunction.hpp"
#include "Game/System/NANDErrorSequence.hpp"
#include "Game/System/NANDManager.hpp"
#include "Game/System/SaveDataHandleSequence.hpp"
#include "Game/System/SaveDataHandler.hpp"
#include "Game/System/SysConfigFile.hpp"
#include "Game/System/UserFile.hpp"
#include "Game/Util.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#undef snprintf
#undef printf

enum { kGoesOn = 10, kFrozen, kEndsGame, kNever };
void* operator new[](size_t n, int) { return calloc(1, n + 64); }
static void nop() {}
static void* sVtable[128];
struct Win { bool open, blocking; int age; const char* msg; int asked; bool yes; };
static Win sWin[3];
alignas(16) static unsigned char sObj[3][4096];
static int idx(const void* p) { for (int i = 0; i < 3; ++i) if (p == sObj[i]) return i; return 2; }
static int sAnswers[8], sAnswerN;  // to "Save?": 1 yes, 0 no
static s32 sResults[4];
static int sSaves;
static char sTrace[512];
static void trace(const char* s) { strncat(sTrace, s, sizeof sTrace - strlen(sTrace) - 1); strncat(sTrace, " ", sizeof sTrace - strlen(sTrace) - 1); }

void SysInfoWindow::appear(const char* m, SysInfoType t, SysInfoTextPos, SysInfoMessageType) {
    Win& w = sWin[idx(this)];
    w = Win{true, t == Type_Blocking, 0, m, 0, false};
    if (t == Type_YesNo) w.yes = sAnswers[sAnswerN++ & 7] != 0;
    trace(m);
    if (t == Type_YesNo) trace(w.yes ? "(yes)" : "(no)");
}
void SysInfoWindow::disappear() { sWin[idx(this)].open = false; }
void SysInfoWindow::forceKill() { sWin[idx(this)].open = false; }
bool SysInfoWindow::isSelectedYes() const { return sWin[idx(this)].yes; }
bool SysInfoWindow::isWait() const { return sWin[idx(this)].open; }
SaveIcon::SaveIcon(const LayoutActor*) : LayoutActor("i", false) {}
LayoutActorFlag::LayoutActorFlag() {}
LayoutActor::LayoutActor(const char*, bool) : NameObj("i") {}
NameObj::NameObj(const char*) {}
NameObj::~NameObj() {}
void NameObj::init(const JMapInfoIter&) {}
void NameObj::initAfterPlacement() {}
void NameObj::movement() {}
void NameObj::draw() const {}
void NameObj::calcAnim() {}
void NameObj::calcViewAndEntry() {}
void NameObj::initWithoutIter() {}
void LayoutActor::movement() {}
void LayoutActor::draw() const {}
void LayoutActor::calcAnim() {}
void LayoutActor::appear() {}
void LayoutActor::kill() {}
void SaveIcon::calcAnim() {}
void SaveIcon::appear() {}
SaveDataHandler::SaveDataHandler(const SysConfigFile*, const UserFile*) : NerveExecutor("h") {}
void SaveDataHandler::update() {}
void SaveDataHandler::copyUserFileMemory(int, int) {}
u32 SaveDataHandler::getEnoughtTempBufferSize() { return 0xF80; }
NANDResultCode SaveDataHandler::getLastResultCode() const { return NANDResultCode(sResults[(sSaves - 1) & 3]); }
void SaveDataHandler::initializeUserFileMemory(int, const UserFile*) {}
bool SaveDataHandler::isDone() const { return true; }
void SaveDataHandler::requestCheckEnableToCreate() {}
void SaveDataHandler::requestLoadSaveData() {}
void SaveDataHandler::requestRemoveSaveData() {}
void SaveDataHandler::requestSaveSaveData() { trace(sResults[sSaves & 3] == 0 ? "[saved]" : "[save fails]"); ++sSaves; }
bool SaveDataHandler::requestVerifyAfterLoadGameDataFile() { return true; }
void SaveDataHandler::restoreGameDataFile(const char*, void*, u32) {}
void SaveDataHandler::storeSysConfigFile(const SysConfigFile*) {}
void SaveDataHandler::storeUserFile(const UserFile*) {}
SysConfigFile::SysConfigFile() {}
void SysConfigFile::loadFromDataBinary(const u8*, u32) {}
UserFile::UserFile() {}
const char* UserFile::getConfigDataName() const { return "config1"; }
const char* UserFile::getGameDataName() const { return "mario1"; }
bool UserFile::isLastLoadedMario() const { return true; }
void UserFile::loadFromConfigDataBinary(const char*, const u8*, u32) {}
void UserFile::loadFromGameDataBinary(const char*, const u8*, u32) {}
void UserFile::makeConfigDataBinary(u8*, u32) const {}
void UserFile::makeGameDataBinary(u8*, u32) const {}
void UserFile::resetAllData() {}
void UserFile::setCreated() {}
void UserFile::setLastLoadedMario(bool) {}
void UserFile::setMiiOrIconId(const void*, const u32*) {}
void UserFile::updateLastModified() {}
namespace MpSaveGame { bool savesAutoconfirm() { return false; } bool savesSuppressed() { return false; } }
extern "C" {
bool mp_active(void) { return false; }
void mp_log(const char*, ...) {}
int port_boot_nosave(int) { return 0; }
void port_log(const char*, ...) {}
void port_log_summary(const char*, ...) {}
int port_snprintf(char* o, size_t n, const char* f, ...) { va_list a; va_start(a, f); int r = vsnprintf(o, n, f, a); va_end(a); return r; }
}
static int sPipe;
static void finish(int how) { (void)!write(sPipe, sTrace, strlen(sTrace)); _exit(how); }
namespace GameSystemFunction {
void requestGoWiiMenu(bool) { finish(kEndsGame); }
void setResetOperationReturnToMenu() {}
}
namespace MR {
SysInfoWindow* createSysInfoWindowExecuteWithChildren() { return reinterpret_cast< SysInfoWindow* >(sObj[0]); }
SysInfoWindow* createSysInfoWindowMiniExecuteWithChildren() { return reinterpret_cast< SysInfoWindow* >(sObj[1]); }
bool isDead(const LayoutActor* a) { return !sWin[idx(a)].open; }
bool isExecuteDrawLayout(const LayoutActor*) { return false; }
bool isEqualString(const char* a, const char* b) { return strcmp(a, b) == 0; }
void requestStarPointerModeSaveLoad(void*) {}
JAISoundHandle* startSystemLevelSE(const char*, s32, s32) { return nullptr; }
JAISoundHandle* startSystemSE(const char*, s32, s32) { return nullptr; }
bool isStep(const NerveExecutor* e, s32 s) { return e->getNerveStep() == s; }
bool isFirstStep(const NerveExecutor* e) { return isStep(e, 0); }
bool isGreaterStep(const NerveExecutor* e, s32 s) { return e->getNerveStep() > s; }
}
template < class F > static int run(F start, char* traceOut) {
    int fd[2];
    if (pipe(fd)) exit(1);
    const pid_t pid = fork();
    if (pid == 0) {
        sPipe = fd[1];
        signal(SIGALRM, [](int) { finish(kFrozen); });
        alarm(4);
        for (void*& v : sVtable) v = reinterpret_cast< void* >(nop);
        for (auto& o : sObj) *reinterpret_cast< void*** >(o) = sVtable;
        SaveDataHandleSequence* q = new SaveDataHandleSequence();
        q->initAfterResourceLoaded();
        start(q);
        for (int turn = 0; turn < 5000; ++turn) {
            for (Win& w : sWin) if (w.open && !w.blocking && ++w.age > 5) w.open = false;  // (the player's button)
            q->update();
            if (!q->isActive() && turn > 2) { trace(q->_24 == 2 ? "-> plays on, as saved" : q->_24 == 3 ? "-> plays on, not saved" : "-> ?"); finish(kGoesOn); }
        }
        finish(kNever);
    }
    close(fd[1]);
    const ssize_t n = read(fd[0], traceOut, 511);
    traceOut[n > 0 ? n : 0] = 0;
    close(fd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : kNever;
}
int main(int, char** argv) {
    const bool on = !strcmp(argv[1], "on");
    int bad = 0;
    auto check = [&](const char* what, auto start, s32 r0, s32 r1, int a0, int a1, int wantOn, int wantOff) {
        sResults[0] = r0; sResults[1] = r1; sAnswers[0] = a0; sAnswers[1] = a1; sAnswers[2] = 0;
        char t[512];
        const int r = run(start, t), want = on ? wantOn : wantOff;
        static const char* const names[] = {"goes on", "FROZEN", "the game ends", "never ends"};
        printf("%s GXV_SAVE_FAIL_GOON=%d: %-34s %-13s | %s\n", r == want ? "ok  " : "FAIL", on, what, r >= kGoesOn && r <= kNever ? names[r - kGoesOn] : "crash", t);
        bad += r != want;
    };
    auto ask = [](SaveDataHandleSequence* q) { q->mCurrentUserFile = new UserFile(); q->startSave(false, false); };
    auto all = [](SaveDataHandleSequence* q) { q->startSaveAll(); };
    check("a save that works", ask, 0, 0, 1, 0, kGoesOn, kGoesOn);
    check("I/O error, then works", ask, NAND_RESULT_UNKNOWN, 0, 1, 1, kGoesOn, kFrozen);
    check("I/O error, player says No", ask, NAND_RESULT_UNKNOWN, 0, 1, 0, kGoesOn, kFrozen);
    check("card full, player says No", ask, NAND_RESULT_MAXBLOCKS, 0, 1, 0, kGoesOn, kEndsGame);
    check("no such file (card away)", ask, NAND_RESULT_NOEXISTS, 0, 1, 1, kGoesOn, kEndsGame);
    check("save without a question, I/O error", all, NAND_RESULT_UNKNOWN, 0, 0, 0, kGoesOn, kFrozen);
    return bad != 0;
}
