// GXV_SAVE_RETRY: the game's own write request (NANDManagerThread::run and executeWriteSequence, cut out of the source by tools/test_save_write_retry.sh) on the real
// nand.cpp and its atomic writer, on a card that is away for a while (open, write, fsync and rename answer an error, stat sees nothing odd), or full.
// The clock and usleep are the test's own.
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <string>
#include <vector>
#include "mp_savefile.h"
#include "revolution/nand.h"

static double sNow = 100.0, sAwayUntil = 0.0;  // seconds
static bool sFull = false;
static bool away() { return sNow < sAwayUntil; }
extern "C" {
int __real_open(const char*, int, ...);
ssize_t __real_write(int, const void*, size_t);
int __real_fsync(int);
int __real_rename(const char*, const char*);
int __wrap_open(const char* p, int f, ...) {
    va_list a; va_start(a, f); const int m = va_arg(a, int); va_end(a);
    if (away()) { errno = EIO; return -1; }
    return __real_open(p, f, m);
}
ssize_t __wrap_write(int fd, const void* b, size_t n) {
    if (away()) { errno = EIO; return -1; }
    return __real_write(fd, b, sFull && n > 4096 ? 4096 : n);
}
int __wrap_fsync(int fd) { if (away()) { errno = EIO; return -1; } return __real_fsync(fd); }
int __wrap_rename(const char* a, const char* b) { if (away()) { errno = EIO; return -1; } return __real_rename(a, b); }
int __wrap_usleep(useconds_t us) { sNow += us / 1e6; return 0; }
int __wrap_clock_gettime(clockid_t, struct timespec* t) { t->tv_sec = (time_t)sNow; t->tv_nsec = (long)((sNow - (double)t->tv_sec) * 1e9); return 0; }
void port_nand_set_root(const char*);
void port_gpu_memory_written(void*, uint32_t) {}
void port_host_job_wait(const char*, void (*fn)(void*), void* a) { fn(a); }
void port_host_alloc_scope_enter(void) {}
void port_host_alloc_scope_leave(void) {}
void port_log(const char*, ...) {}
void port_log_summary(const char* f, ...) { va_list a; va_start(a, f); printf("       log: "); vprintf(f, a); printf("\n"); va_end(a); }
int port_nand_write_again(const char* path, s32 result, int attempt);
}
struct NANDRequestInfo {
    char mPath[64] = "GameData.bin";
    u32 _40 = 1, mFsBlock = 0, mInode = 0;
    s32 mType = 2, mResult = 0;
    const void* mWriteBuf = nullptr;
    const char* mMoveDestDir = nullptr;
    u32* mCheckAnswer = nullptr;
    void (*_54)(NANDRequestInfo*) = nullptr;
    u8 mPermission = 60, mAttribute = 0;
};
struct NANDManagerThread { int mQueue = 0; void* run(); void executeWriteSequence(NANDRequestInfo*); void executeReadSequence(NANDRequestInfo*) {} };
using OSMessage = void*;
enum { OS_MESSAGE_BLOCK = 1 };
struct Done {};
static NANDRequestInfo* sNext = nullptr;
static void OSInitFastCast() {}
static void OSReceiveMessage(int*, OSMessage* m, int) { if (!sNext) throw Done{}; *m = sNext; sNext = nullptr; }
#include "save_write_retry_actual.inc"

static std::vector<uint8_t> image(uint8_t fill) {
    std::vector<uint8_t> v(0x10000, 0);
    auto put = [&](uint32_t at, uint32_t x) { memcpy(&v[at], &x, 4); };
    uint32_t off = 0x140, e = 0;
    auto add = [&](const char* n, uint32_t size) { snprintf((char*)&v[16 + e * 16], 12, "%s", n); put(16 + e * 16 + 12, off); memset(&v[off], fill, size); off += size; ++e; };
    for (int s = 1; s <= 6; ++s) {
        char n[12];
        snprintf(n, sizeof n, "mario%d", s); add(n, 0xF80);
        snprintf(n, sizeof n, "luigi%d", s); add(n, 0xF80);
        snprintf(n, sizeof n, "config%d", s); add(n, 0x60);
    }
    add("sysconf", 0x80);
    put(4, 2); put(8, e); put(12, off);
    if (!mp_save_finalize(v.data(), (uint32_t)v.size())) { printf("image\n"); exit(1); }
    v.resize(mp_save_disk_length(v.data()));
    return v;
}
static std::vector<uint8_t> slurp(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    int c; while ((c = fgetc(f)) != EOF) v.push_back((uint8_t)c);
    fclose(f); return v;
}
static s32 save(const std::vector<uint8_t>& img, double* took) {
    NANDRequestInfo r;
    r.mWriteBuf = img.data(); r.mFsBlock = (u32)img.size();
    sNext = &r;
    const double t0 = sNow;
    NANDManagerThread t;
    try { t.run(); } catch (Done&) {}
    *took = sNow - t0;
    return r.mResult;
}
int main(int, char** argv) {
    const bool on = !strcmp(argv[1], "on");
    const std::string root = argv[2], file = root + "/title/00010000/524d4750/data/GameData.bin";
    port_nand_set_root(root.c_str());
    int bad = 0;
    std::vector<uint8_t> onCard;
    uint8_t n = 1;
    auto check = [&](const char* what, double awayS, bool full, bool wantOn, bool wantOff) {
        const std::vector<uint8_t> img = image(n++);
        sAwayUntil = sNow + awayS; sFull = full;
        double took = 0;
        const s32 r = save(img, &took);
        sAwayUntil = 0; sFull = false;
        const bool ok = r == NAND_RESULT_OK, want = on ? wantOn : wantOff;
        if (ok) onCard = img;
        const bool whole = slurp(file) == onCard;  // (the new save, or the one before it, never anything else)
        printf("%s GXV_SAVE_RETRY=%d: %-28s result %d after %.1f s, the file is %s\n", ok == want && whole ? "ok  " : "FAIL", on, what, r, took, whole ? ok ? "the new save" : "the save before" : "WRONG");
        bad += ok != want || !whole;
    };
    check("card there", 0, false, true, true);
    check("card away for 0.1 s", 0.1, false, true, false);
    check("card away for 6 s", 6, false, true, false);
    check("card away for a minute", 60, false, false, false);
    check("card full", 0, true, false, false);
    check("card there again", 0, false, true, true);
    return bad != 0;
}
