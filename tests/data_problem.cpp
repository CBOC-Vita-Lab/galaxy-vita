// The actual disc layer (dvd.cpp) and bootstrap (boot.cpp) on folders that cannot be played: the text the loading screen gets with GXV_DATA_FIND=1
// (the cause and the place) and with 0 (the one text of 3.2.4 for every cause), the log line, and that nothing in the folder changes.
// Each case is its own process: the root and the disc are chosen once. No game data, no device.
#include <sys/wait.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "../platform/src/dvd/dvd.cpp"
#include "../platform/src/port/boot.cpp"
namespace fs = std::filesystem;

static std::string sLog, sShown;
static int sGuardCleared = 0;
struct Shown {};
extern "C" void port_host_alloc_scope_enter(void) {}
extern "C" void port_host_alloc_scope_leave(void) {}
extern "C" void port_gpu_memory_written(void*, uint32_t) {}
extern "C" void port_log(const char*, ...) {}
extern "C" void port_log_flush(void) {}
extern "C" void port_log_summary(const char* fmt, ...) {
    char line[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    sLog += std::string(line) + "\n";
}
extern "C" void port_fatal(const char*, ...) { std::puts("FAIL: port_fatal"); std::exit(1); }
extern "C" int port_vgx_vita_fail(const char* text) { sShown = text; throw Shown{}; }
extern "C" void port_launch_guard_clear(const char*) { ++sGuardCleared; }
extern "C" int port_mem_init(void) { return 1; }
extern "C" void port_os_time_init(void) {}
extern "C" int64_t port_host_time_ns(void) { return 0; }
extern "C" BOOL OSDisableInterrupts(void) { return 0; }
extern "C" BOOL OSRestoreInterrupts(BOOL) { return 0; }
extern "C" OSThread* OSGetCurrentThread(void) { return nullptr; }
extern "C" void OSInitThreadQueue(OSThreadQueue*) {}
extern "C" s32 OSSuspendThread(OSThread*) { throw Shown{}; }

static void put(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
static std::string be(uint32_t v) { return {char(v >> 24), char(v >> 16), char(v >> 8), char(v)}; }
static std::string table(const std::string& lang) {
    const std::string names = lang + '\0' + "a.arc" + '\0';
    return be(0x01000000) + be(0) + be(3) + be(0x01000000) + be(0) + be(3) + be(uint32_t(lang.size() + 1)) + be(0x100) + be(64) + names;
}
static std::string listing(const fs::path& root) {
    std::string s;
    if (fs::exists(root))
        for (const auto& e : fs::recursive_directory_iterator(root)) s += e.path().string() + (e.is_regular_file() ? std::to_string(e.file_size()) : "") + "\n";
    return s;
}

// Runs one start in a child; the child checks and reports.
static int run(const char* name, const fs::path& root, const char* find, const char* expect, const char* expectLog, bool init = false) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        setenv("GXV_DATA_FIND", find, 1);
        const std::string before = listing(root);
        try {
            if (init) { port_dvd_set_root(root.c_str()); DVDInit(); }
            else port_boot(root.c_str(), "/nowhere/saves");
        } catch (const Shown&) {}
        const bool on = find[0] == '1';
        const bool ok = sShown.find(expect) != std::string::npos && (!on || sLog.find(expectLog) != std::string::npos) && sGuardCleared == (on ? 1 : 0) && listing(root) == before;
        std::string flat = sShown;
        for (char& c : flat) if (c == '\n') c = '|';
        std::printf("%s: GXV_DATA_FIND=%s %s: %s\n", ok ? "ok" : "FAIL", find, name, flat.c_str());
        if (!ok) std::printf("%s", sLog.c_str());
        std::fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return st != 0;
}

// The note about missing files, and the check of the texts' first bytes, in a child of their own as well.
template <class F> static int child(const char* name, const char* find, F&& body) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        setenv("GXV_DATA_FIND", find, 1);
        const bool ok = body();
        std::printf("%s: GXV_DATA_FIND=%s %s\n", ok ? "ok" : "FAIL", find, name);
        if (!ok) std::printf("%s", sLog.c_str());
        std::fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return st != 0;
}
static std::string noticeOf(const char* root) {
    port_dvd_set_root(root);
    if (!loadFst()) return "no table";
    takeCensus(readFst(sDataRoot));
    return port_dvd_copy_notice();
}

int main() {
    const fs::path t = fs::path(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") / ("data_problem." + std::to_string(getpid()));
    fs::create_directories(t);
    fs::current_path(t);  // (short paths, as the console's)
    fs::create_directories("empty");
    put("cut/sys/fst.bin", table("UsEnglish").substr(0, 30));
    put("other/sys/fst.bin", table("SomethingElse"));
    put("notexts/sys/fst.bin", table("UsEnglish"));
    int bad = 0;
    const struct { const char* name; const char* dir; const char* expect; const char* log; } cases[] = {
        {"no folder", "none", "no folder", "no such folder"},
        {"empty folder", "empty", "there is no sys/fst.bin in", "no file table"},
        {"cut table", "cut", "damaged: sys/fst.bin has 30 bytes", "damaged file table"},
        {"another disc", "other", "not from a disc the game knows", "another disc"},
        {"texts missing", "notexts", "Missing: files/UsEnglish/MessageData/Message.arc", "texts missing"},
    };
    for (const auto& c : cases) {
        bad += run(c.name, c.dir, "1", c.expect, c.log);
        bad += run(c.name, c.dir, "0", "Game files not found in ux0:data/smg/game. See the install guide.", "");
    }
    {   // a table that is whole but points nowhere: refused later, by DVDInit
        std::string b = table("UsEnglish");
        b[25] = 0x7F;  // (the name of the second entry)
        put("bad/sys/fst.bin", b);
        put("bad/files/UsEnglish/MessageData/Message.arc", "CRAR");
        bad += run("bad entry", "bad", "1", "damaged: sys/fst.bin", "damaged file table", true);
        bad += run("bad entry", "bad", "0", "Game file list is unreadable", "", true);
    }
    const std::string arc = "CRAR" + std::string(60, '\1');
    for (const char* d : {"whole", "gap", "hollow", "raw", "packed", "zeros"}) {
        put(fs::path(d) / "sys/fst.bin", table("UsEnglish"));
        put(fs::path(d) / "files/UsEnglish/MessageData/Message.arc", arc);
        put(fs::path(d) / "files/UsEnglish/a.arc", arc);
    }
    fs::remove("gap/files/UsEnglish/a.arc");
    put("hollow/files/UsEnglish/a.arc", "");
    bad += child("a whole copy: no note, sizes taken", "1", [] { return noticeOf("whole").empty() && sLog.find("not complete") == std::string::npos && sFst[2].size == 64; });
    bad += child("a missing file is named on the screen and in the log", "1", [] {
        return noticeOf("gap").find("1 game file is missing or damaged: UsEnglish/a.arc\n") == 0 && sLog.find("1 are missing, 0 empty") != std::string::npos; });
    bad += child("the log line only", "0", [] { return noticeOf("gap").empty() && sLog.find("1 are missing, 0 empty") != std::string::npos; });
    bad += child("an empty file is named", "1", [] {
        port_dvd_set_root("hollow");
        if (!loadFst()) return false;
        sFst[2].size = 0;  // (as the folder's listing gives it)
        takeCensus(readFst(sDataRoot));
        return std::string(port_dvd_copy_notice()).find("UsEnglish/a.arc") != std::string::npos && sLog.find("0 are missing, 1 empty") != std::string::npos; });
    // a.arc has 64 bytes on the disc; prepared, 40: whole when its own header says 40 (Creeper.arc and three more of a good copy are so), cut when it says more
    const auto prepared = [](uint32_t says) { std::string h = std::string("CRAR") + char(says) + std::string(3, '\0') + '\x20'; h.resize(40); return h; };
    for (const char* d : {"small", "halfway"}) {
        put(fs::path(d) / "sys/fst.bin", table("UsEnglish"));
        put(fs::path(d) / "files/UsEnglish/a.arc", prepared(d[0] == 's' ? 40 : 64));
        put(fs::path(d) / "files/UsEnglish/MessageData/Message.arc", arc);
    }
    const auto listed = [](const char* root) {
        port_dvd_set_root(root);
        if (!loadFst()) return std::string("no table");
        sFst[2].size = 40;  // (as the folder's listing gives it)
        takeCensus(readFst(sDataRoot));
        return std::string(port_dvd_copy_notice());
    };
    bad += child("a prepared archive that is shorter than the disc's: nothing on the screen, no fault in the log", "1", [&] { return listed("small").empty() && sLog.empty(); });
    bad += child("a prepared archive that is cut: named", "1", [&] {
        return listed("halfway").find("1 game file is missing or damaged: UsEnglish/a.arc\n") == 0 && sLog.find("0 are missing, 0 empty, 1 cut short (first: UsEnglish/a.arc") != std::string::npos; });
    put("raw/files/UsEnglish/MessageData/Message.arc", "RARC" + std::string(60, '\1'));
    put("packed/files/UsEnglish/MessageData/Message.arc", "Yaz0" + std::string(12, '\0') + "\xff" + "RARC" + std::string(60, '\1'));
    put("zeros/files/UsEnglish/MessageData/Message.arc", std::string(64, '\0'));
    for (const char* d : {"raw", "packed"}) {
        bad += run("files straight from the disc", d, "1", "come straight from the disc", "not prepared");
        bad += child("files straight from the disc: started, and crashed in the first text", "0", [d] { port_dvd_set_root(d); return port_dvd_disc() != nullptr; });
    }
    bad += run("texts full of zeros", "zeros", "1", "A game file is empty: files/UsEnglish/MessageData/Message.arc", "texts empty");
    fs::current_path("/");
    fs::remove_all(t);
    std::printf("%s: %d failed\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
