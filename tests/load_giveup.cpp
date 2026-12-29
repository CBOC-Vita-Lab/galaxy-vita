// GXV_DVD_GIVEUP_S: the game's own loader (FileRipper.cpp, cut out by tools/test_load_giveup.sh) on the real disc layer (dvd.cpp, real worker, real files)
// when a file is deleted after its size was noted, or can be opened but not read. With 0 (3.2.4) the loader never comes back; the clock is the test's own.
#include <sys/wait.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../platform/src/dvd/dvd.cpp"
#if __has_include("port/arc_check.h")
#include "port/arc_check.h"  // (FileRipper.cpp uses it when the archive check is in)
#endif

static int64_t sClock = 1000000000;
static std::string sLog, sShown;
static bool sScreen = false;      // the loading screen can show a text
static unsigned sResumes = 0, sPictures = 0;
static int sGuardCleared = 0;
static void (*sEachPicture)() = nullptr;
struct Ended { std::string text; };
struct Parked {};
struct WorkerFinished {};
static std::string vtext(const char* fmt, va_list a) { char line[600]; vsnprintf(line, sizeof line, fmt, a); return line; }
extern "C" {
void port_host_alloc_scope_enter(void) {}
void port_host_alloc_scope_leave(void) {}
void port_gpu_memory_written(void*, uint32_t) {}
void port_log(const char*, ...) {}
void port_log_flush(void) {}
void port_log_summary(const char* fmt, ...) { va_list a; va_start(a, fmt); sLog += vtext(fmt, a) + "\n"; va_end(a); }
void port_fatal(const char* fmt, ...) { va_list a; va_start(a, fmt); const std::string t = vtext(fmt, a); va_end(a); throw Ended{t}; }
int port_vgx_vita_fail(const char* text) { if (!sScreen) return 0; sShown = text; return 1; }
void port_launch_guard_clear(const char*) { ++sGuardCleared; }
unsigned port_resume_generation(void) { return sResumes; }
unsigned port_resume_app_generation(void) { return 0; }
int64_t port_host_time_ns(void) { return sClock; }
int64_t port_gap_threshold_ns(void) { return 0; }
int64_t port_gap_age_ns(void) { return 0; }
void port_irq_raise(int) { throw WorkerFinished{}; }
BOOL OSDisableInterrupts(void) { return 0; }
BOOL OSRestoreInterrupts(BOOL) { return 0; }
OSThread* OSGetCurrentThread(void) { return nullptr; }
void OSInitThreadQueue(OSThreadQueue*) {}
void OSWakeupThread(OSThreadQueue*) {}
s32 OSSuspendThread(OSThread*) { throw Parked{}; }
void OSSleepThread(OSThreadQueue*) {  // the caller of DVDReadPrio sleeps: the worker serves the request, its interrupt completes it
    std::thread([] { try { workerMain(); } catch (const WorkerFinished&) {} }).join();
    dvdIrq();
}
void OSInitMutex(OSMutex*) {}
void OSLockMutex(OSMutex*) {}
void OSUnlockMutex(OSMutex*) {}
void OSReport(const char*, ...) {}
void OSPanic(const char*, int, const char*, ...) { std::abort(); }
void DCInvalidateRange(void*, u32) {}
void DCStoreRangeNoSync(void*, u32) {}
void VIWaitForRetrace(void) {
    sClock += 16683333;
    if (++sPictures > 60 * 600) throw Ended{"still asking after ten minutes"};
    if (sEachPicture) sEachPicture();
}
}
struct JKRHeap {
    static void* alloc(size_t n, int, JKRHeap*) { return std::malloc(n); }
    static void free(void* p, JKRHeap*) { std::free(p); }
};
void* operator new[](size_t n, JKRHeap*, int) { return std::malloc(n); }
namespace MR { static void copyMemory(void* d, const void* s, u32 n) { std::memcpy(d, s, n); } }
class FileRipper { public:
    enum AllocDirection { Head, Tail };
    static void setup(u32, JKRHeap*); static s32 checkCompressed(const u8*);
    static void* loadToMainRAM(const char*, u8*, bool, JKRHeap*, AllocDirection);
    static bool decompressFromDVD(DVDFileInfo*, void*, u32, u32, const u8*, u32);
    static bool decompressSzsSub(u8*, u8*); static u8* readSrcDataFirst(); static u8* readSrcDataNext(u8*);
};
#include "ripper.inc"

static std::string sFile;
static void write(unsigned bytes) {
    FILE* f = fopen(sFile.c_str(), "wb");
    for (unsigned i = 0; i < bytes; ++i) fputc('x', f);
    fclose(f);
}
static double seconds() { return sPictures / 59.94; }

enum class File { There, Deleted, Unreadable };
// One case in a child of its own (the switch is read once). `check` gets how the load ended.
template <class F> static int run(const char* name, File file, const char* giveUp, F&& check) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        if (giveUp) setenv("GXV_DVD_GIVEUP_S", giveUp, 1); else unsetenv("GXV_DVD_GIVEUP_S");
        for (auto& d : sReopenDelayMs) d = 0;
        sFst.resize(2);
        sFst[0].isDir = true;
        sFst[0].next = 2;
        sFst[1].name = "a.arc";
        sFst[1].hostPath = sFile;
        buildFstPathHash();
        write(400000);
        entrySize(1);  // (its size is noted)
        if (file == File::Deleted) unlink(sFile.c_str());
        if (file == File::Unreadable) sFst[1].hostPath = "/proc/self/mem";  // (opens, a regular file, and every read of its start is an I/O error)
        FileRipper::setup(0x20000, nullptr);
        std::string end = "returned nothing";
        try {
            if (void* p = FileRipper::loadToMainRAM("/a.arc", nullptr, true, nullptr, FileRipper::Tail)) { end = "loaded"; std::free(p); }
        } catch (const Ended& e) { end = e.text; } catch (const Parked&) { end = "parked"; }
        const bool ok = check(end);
        std::printf("%s: %s: after %.1f s: %s\n", ok ? "ok" : "FAIL", name, seconds(), end.c_str());
        if (!ok) std::printf("%s%s\n", sLog.c_str(), sShown.c_str());
        std::fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return st != 0;
}
static bool in(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

int main() {
    char root[] = "/tmp/load-giveup-XXXXXX";
    if (!mkdtemp(root)) return 1;
    sDataRoot = root;
    mkdir((sDataRoot + "/files").c_str(), 0777);
    sFile = sDataRoot + "/files/a.arc";
    int bad = 0;
    bad += run("a file that is there", File::There, nullptr, [](const std::string& e) { return e == "loaded" && sPictures == 0 && !sGiveUpAny; });
    bad += run("deleted, in play", File::Deleted, nullptr, [](const std::string& e) {
        return in(e, "a.arc is gone from the memory card") && seconds() > 4.5 && seconds() < 8 && in(sLog, "file-missing: a.arc: it was") && sGuardCleared == 0; });
    sScreen = true;
    bad += run("deleted, at the loading screen", File::Deleted, nullptr, [](const std::string& e) {
        return e == "parked" && in(sShown, "A game file is gone: a.arc\nCopy the prepared") && sGuardCleared == 1; });
    sScreen = false;
    bad += run("deleted, 0 = as 3.2.4", File::Deleted, "0", [](const std::string& e) { return in(e, "still asking"); });
    sEachPicture = [] { if (sPictures == 200) write(400000); };
    bad += run("deleted, and back after 3 s", File::Deleted, nullptr, [](const std::string& e) { return e == "loaded" && sPictures == 200 && !sGiveUpAny; });
    sEachPicture = [] { if (sPictures % 100 == 0) ++sResumes; if (sPictures == 1000) write(400000); };
    bad += run("the console sleeps again and again: the count starts anew", File::Deleted, nullptr, [](const std::string& e) { return e == "loaded" && sPictures == 1000; });
    sEachPicture = nullptr;
    bad += run("there, but no read works", File::Unreadable, nullptr, [](const std::string& e) { return in(e, "cannot be read") && seconds() > 59 && seconds() < 62; });
    bad += run("there, but no read works, 10", File::Unreadable, "10", [](const std::string& e) { return in(e, "cannot be read") && seconds() > 9 && seconds() < 12; });
    unlink(sFile.c_str());
    rmdir((sDataRoot + "/files").c_str());
    rmdir(root);
    std::printf("%s: %d failed\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
