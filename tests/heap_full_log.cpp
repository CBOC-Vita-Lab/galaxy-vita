// What the player's log says when a game heap is full (HeapMemoryWatcher.cpp memoryErrorCallback) and how much a scene left of its heaps
// (GameSystemSceneController.cpp portLogSceneHeaps). The two functions are the shipped text, cut out by tools/test_heap_full_log.sh.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#define TARGET_PC 1
using u8 = uint8_t; using u32 = uint32_t; using s32 = int32_t;
static std::string sLog;
static int sPanics = 0;
extern "C" void port_log_summary(const char* fmt, ...) {
    char line[400];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    sLog += std::string(line) + "\n";
}
static void OSReport(const char*, ...) {}  // (not in a player's log)
static void OSPanic(const char*, int, const char*) { ++sPanics; }
struct JKRHeap {
    s32 left;
    s32 getFreeSize() { return left; }
    s32 getTotalFreeSize() { return left; }
    u32 getMaxAllocatableSize(int) { return left; }
    u8* getStart() { return nullptr; }
    u8* getEnd() { return nullptr; }
};
struct SceneControlInfo { char mScene[32]; char mStage[32]; };
struct GameSystemSceneController { SceneControlInfo mCurrSceneControlInfo; };
struct GameSystem { GameSystemSceneController* mSceneController; };
struct HeapMemoryWatcher {
    JKRHeap *mStationedHeapNapa{}, *mStationedHeapGDDR{}, *mGameHeapNapa{}, *mGameHeapGDDR{}, *mFileCacheHeap{}, *mSceneHeapNapa{}, *mSceneHeapGDDR{};
    static JKRHeap* sRootHeapGDDR3;
    static void memoryErrorCallback(void*, u32, int);
};
JKRHeap* HeapMemoryWatcher::sRootHeapGDDR3;
template <class T> struct SingletonHolder { static T* instance; static T* get() { return instance; } };
template <class T> T* SingletonHolder<T>::instance = nullptr;
namespace MR {
static JKRHeap* getSceneHeapNapa() { return SingletonHolder<HeapMemoryWatcher>::get()->mSceneHeapNapa; }
static JKRHeap* getSceneHeapGDDR3() { return SingletonHolder<HeapMemoryWatcher>::get()->mSceneHeapGDDR; }
}
#include "callback.inc"
#include "sceneheaps.inc"

static int sFailed = 0;
static void check(bool ok, const char* what) {
    if (!ok) { ++sFailed; std::printf("FAIL: %s\n%s", what, sLog.c_str()); }
}
static bool has(const char* part) { return sLog.find(part) != std::string::npos; }

int main() {
    JKRHeap failing{1000};
    HeapMemoryWatcher::memoryErrorCallback(&failing, 4096, 32);
    check(sPanics == 1 && has("size 4096 alignment 32, stage (none yet)"), "before the game has its heaps: the request is named, nothing is read through null");
    GameSystem system{nullptr};
    SingletonHolder<GameSystem>::instance = &system;
    HeapMemoryWatcher::memoryErrorCallback(&failing, 4096, 32);
    check(sPanics == 2, "before the scene controller exists");
    GameSystemSceneController controller{{"Game", "OceanRingGalaxy"}};
    system.mSceneController = &controller;
    HeapMemoryWatcher watcher;
    SingletonHolder<HeapMemoryWatcher>::instance = &watcher;
    sLog.clear();
    portLogSceneHeaps("Game", "OceanRingGalaxy");
    check(sLog.empty(), "no scene heaps: no line");
    JKRHeap napa{300 * 1024}, gddr{2048 * 1024};
    watcher.mSceneHeapNapa = &napa;
    watcher.mSceneHeapGDDR = &gddr;
    portLogSceneHeaps("Game", "OceanRingGalaxy");
    check(has("scene-heap: Game OceanRingGalaxy: 300 and 2048 KiB were left"), "a scene that ends says what was left");
    sLog.clear();
    HeapMemoryWatcher::memoryErrorCallback(&napa, 999999, 4);
    check(sPanics == 3 && has("size 999999 alignment 4, stage OceanRingGalaxy") && has("scene Napa") && has("free 307200"), "a full scene heap: stage, size and every heap's room");
    std::printf("%s: heap lines of the player's log\n", sFailed ? "FAIL" : "PASS");
    return sFailed != 0;
}
