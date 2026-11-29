// The disc reader after the system took its files away (console sleep, Home menu): real worker, synthetic files, no device.
// A stream (JASAramStream) reads its file block by block; one failed read silences every stream until the game restarts, so the
// worker must reopen a file whose descriptor stopped working and repeat the read.  The "descriptor taken away" is made real:
// the descriptor the worker cached is closed behind its back, so the next pread answers EBADF.
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <string>
#include <sys/resource.h>

#include "../platform/src/dvd/dvd.cpp"

namespace {
struct WorkerFinished {};
unsigned callbacks;
s32 lastResult;
std::atomic<unsigned> resumeGeneration{0}, appResumeGeneration{0};

void require(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}
void completed(s32 result, DVDFileInfo*) { lastResult = result; ++callbacks; }

// One read through the real worker thread; returns the callback's result.
s32 readBlock(unsigned entry, unsigned char* out, unsigned length, unsigned offset) {
    DVDFileInfo file{};
    require(DVDFastOpen(entry, &file), "entry opens");
    require(DVDReadAsyncPrio(&file, out, (s32)length, (s32)offset, completed, 2), "request submits");
    const unsigned before = callbacks;
    std::thread worker([] {
        try { workerMain(); } catch (const WorkerFinished&) {}
    });
    worker.join();
    dvdIrq();
    require(callbacks == before + 1, "exactly one callback");
    return lastResult;
}
unsigned char patternAt(unsigned offset) { return (unsigned char)((offset * 31u + 7u) & 0xFF); }
void writeStream(const std::string& path, unsigned size) {
    FILE* f = fopen(path.c_str(), "wb");
    require(f != nullptr, "stream file created");
    for (unsigned i = 0; i < size; ++i) { const unsigned char b = patternAt(i); fwrite(&b, 1, 1, f); }
    require(fclose(f) == 0, "stream file written");
}
bool blockMatches(const unsigned char* data, unsigned length, unsigned offset) {
    for (unsigned i = 0; i < length; ++i) if (data[i] != patternAt(offset + i)) return false;
    return true;
}
// What the system does to the files while the console sleeps: the descriptor numbers stay in the cache but no longer work.
void takeDescriptorsAway() {
    for (auto& slot : sOpenFiles) if (slot.fd >= 0) close(slot.fd);  // (slot.fd stays: the cache does not know)
}
}

extern "C" void port_host_alloc_scope_enter(void) {}
extern "C" void port_host_alloc_scope_leave(void) {}
extern "C" void port_gpu_memory_written(void*, uint32_t) {}
extern "C" void OSWakeupThread(OSThreadQueue*) {}
extern "C" void port_irq_raise(int irq) {
    require(irq == PORT_IRQ_DVD, "worker raises DVD completion");
    throw WorkerFinished{};
}
extern "C" unsigned port_resume_generation(void) { return resumeGeneration.load(); }
extern "C" unsigned port_resume_app_generation(void) { return appResumeGeneration.load(); }

int main(int argc, char** argv) {
    require(argc == 2, "expected on or off");
    const bool on = std::string(argv[1]) == "on";
    setenv("GXV_DVD_REOPEN", on ? "1" : "0", 1);
    setenv("GXV_RESUME_RESET", "1", 1);
    char root[] = "/tmp/galaxy-dvd-resume-XXXXXX";
    require(mkdtemp(root), "private fixture directory");
    const std::string directory(root);
    sFst.resize(6);
    for (unsigned i = 0; i < sFst.size(); ++i) {
        sFst[i].hostPath = directory + "/file-" + std::to_string(i);
        sFst[i].isDir = false;
        sFst[i].size = -1;
    }
    constexpr unsigned kBlock = 4096, kBlocks = 12;
    writeStream(sFst[1].hostPath, kBlock * kBlocks);
    writeStream(sFst[2].hostPath, kBlock * kBlocks);
    for (auto& d : sReopenDelayMs) d = 0;

    // The stream: block after block, the descriptors taken away after the fourth.
    unsigned char block[kBlock];
    unsigned failures = 0, good = 0;
    for (unsigned i = 0; i < kBlocks; ++i) {
        if (i == 4) takeDescriptorsAway();
        memset(block, 0xCC, sizeof block);
        const s32 r = readBlock(1, block, kBlock, i * kBlock);
        if (r == (s32)kBlock && blockMatches(block, kBlock, i * kBlock)) ++good; else ++failures;
    }
    if (on) {
        require(failures == 0 && good == kBlocks, "the stream continues through a taken-away descriptor");
        require(sReopenRecovered == 1, "exactly one recovery");
    } else {
        require(failures >= 1, "without the retry the read after the sleep fails (what silenced the music)");
        return std::printf("PASS: GXV_DVD_REOPEN=0 keeps the old behaviour (%u of %u blocks failed after the descriptors went)\n", failures, kBlocks), 0;
    }

    // A file that is really gone (not a resume problem) still fails at once, with no waiting: ENOENT is not retried.
    for (auto& d : sReopenDelayMs) d = 1000;
    require(unlink(sFst[2].hostPath.c_str()) == 0, "file removed");
    const auto t0 = std::chrono::steady_clock::now();
    require(readBlock(2, block, kBlock, 0) == -1, "a vanished file still fails");
    require(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500), "a vanished file is not retried");
    for (auto& d : sReopenDelayMs) d = 0;

    // The card is not ready for a moment: the open is refused (descriptor table full here) and goes through on a later try.
    writeStream(sFst[3].hostPath, kBlock);
    for (auto& slot : sOpenFiles) if (slot.fd >= 0) { close(slot.fd); slot.fd = -1; }
    struct rlimit old{};
    require(getrlimit(RLIMIT_NOFILE, &old) == 0, "rlimit read");
    std::vector<int> hog;
    for (;;) { int fd = open("/dev/null", O_RDONLY); if (fd < 0) break; hog.push_back(fd); if (hog.size() > 70000) break; }
    require(errno == EMFILE, "descriptor table is full");
    sReopenDelayMs[0] = 0; sReopenDelayMs[1] = 40; sReopenDelayMs[2] = 40; sReopenDelayMs[3] = 400;
    std::thread card([&hog] { std::this_thread::sleep_for(std::chrono::milliseconds(60)); for (int fd : hog) close(fd); hog.clear(); });
    const unsigned recoveredBefore = sReopenRecovered;
    const s32 late = readBlock(3, block, kBlock, 0);
    card.join();
    require(late == (s32)kBlock && blockMatches(block, kBlock, 0), "an open refused for a moment is retried and works");
    require(sReopenRecovered == recoveredBefore + 1, "the late open counts as a recovery");
    for (auto& d : sReopenDelayMs) d = 0;

    // The resume report (GXV_RESUME_RESET=1): cached files and windows are dropped before the next request.
    require(readBlock(1, block, kBlock, 0) == (s32)kBlock, "read before the resume");
    bool cached = false;
    for (auto& slot : sOpenFiles) cached |= slot.fd >= 0;
    require(cached, "a descriptor is cached");
    sRa.Set(0, 1, 0, 1);
    resumeGeneration = 1;
    noteResume();
    cached = false;
    for (auto& slot : sOpenFiles) cached |= slot.fd >= 0;
    require(!cached && sRa.slot[0].entry == ~0u && sMovieWin.entry == ~0u, "a resume drops descriptors and windows");
    noteResume();
    require(readBlock(1, block, kBlock, 8 * kBlock) == (s32)kBlock && blockMatches(block, kBlock, 8 * kBlock), "reads work after the resume");
    require(sReopenRecovered == recoveredBefore + 1, "the dropped files were opened afresh, not 'recovered'");

    // (3.0) A descriptor the system took away may answer with an error a missing file would also give (here EISDIR: the cached
    // number now names a directory).  The first reopen is made anyway.
    {
        require(readBlock(1, block, kBlock, 0) == (s32)kBlock, "cached again");
        int dirFd = open("/", O_RDONLY);
        require(dirFd >= 0, "a directory descriptor");
        for (auto& slot : sOpenFiles) if (slot.fd >= 0 && slot.entry == 1) { dup2(dirFd, slot.fd); }
        close(dirFd);
        memset(block, 0xCC, sizeof block);
        require(readBlock(1, block, kBlock, 3 * kBlock) == (s32)kBlock && blockMatches(block, kBlock, 3 * kBlock),
                "a descriptor failing with a non-retriable error is reopened once");
    }

    // (3.0) The card comes back late after a resume: the open is refused for longer than the short ladder; within the resume
    // window the long steps are taken, outside it they are not.
    {
        writeStream(sFst[4].hostPath, kBlock);
        for (auto& slot : sOpenFiles) if (slot.fd >= 0) { close(slot.fd); slot.fd = -1; }
        for (unsigned i = 0; i < sizeof sReopenDelayMs / sizeof sReopenDelayMs[0]; ++i) sReopenDelayMs[i] = i < kReopenShortSteps ? 0 : 150;
        resumeGeneration = 0; sResumeSeen = 0; sResumeNs = 0;
        std::vector<int> jam;
        for (;;) { int fd = open("/dev/null", O_RDONLY); if (fd < 0) break; jam.push_back(fd); if (jam.size() > 70000) break; }
        std::thread card2([&jam] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); for (int fd : jam) close(fd); jam.clear(); });
        const s32 outside = readBlock(4, block, kBlock, 0);
        card2.join();
        require(outside == -1, "no resume reported: the short ladder gives up");
        jam.clear();
        for (;;) { int fd = open("/dev/null", O_RDONLY); if (fd < 0) break; jam.push_back(fd); if (jam.size() > 70000) break; }
        resumeGeneration = 7;  // (a resume was just reported)
        std::thread card3([&jam] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); for (int fd : jam) close(fd); jam.clear(); });
        const s32 inside = readBlock(4, block, kBlock, 0);
        card3.join();
        require(inside == (s32)kBlock && blockMatches(block, kBlock, 0), "a resume was reported: the long ladder waits for the card");
        for (auto& d : sReopenDelayMs) d = 0;
    }

    // (fix33 A1) the window starts at the resume (noteResume), not at the first failing read: a failure long after it gets the short ladder.
    {
        sResumeNs = port_host_time_ns() - 25000000000ll;   // the resume was 25 s ago
        require(!recentResume(), "a resume 25 s ago is outside the window");
        sResumeNs = port_host_time_ns() - 1000000000ll;
        require(recentResume(), "a resume 1 s ago is inside it");
        sResumeNs = 0;
    }

    // (fix33 A2) A plain PS-button return (app resume, no system resume): nothing is dropped up front; the caches are closed once when
    // a read fails inside the window.
    {
        require(readBlock(1, block, kBlock, 0) == (s32)kBlock, "cached before the app resume");
        bool had = false;
        for (auto& slot : sOpenFiles) had |= slot.fd >= 0;
        require(had, "a descriptor is cached");
        appResumeGeneration = 1;
        noteResume();
        bool kept = false;
        for (auto& slot : sOpenFiles) kept |= slot.fd >= 0;
        require(kept, "an app resume keeps the cached descriptors");
        require(recentResume(), "an app resume opens the window at once");
        // a second cached file, then both descriptors die; the read of one fails and the reread closes the other one as well
        writeStream(sFst[2].hostPath, kBlock * 2);
        require(readBlock(2, block, kBlock, 0) == (s32)kBlock, "second file cached");
        takeDescriptorsAway();
        const unsigned rec = sReopenRecovered;
        require(readBlock(1, block, kBlock, kBlock) == (s32)kBlock, "the failing read recovers");
        require(sReopenRecovered == rec + 1, "one recovery");
        bool other = false;
        for (auto& slot : sOpenFiles) if (slot.fd >= 0 && slot.entry == 2) other = true;
        require(!other, "the first failure after the app resume closed the other cached descriptors too");
        require(!sLazyDropPending, "the lazy drop is made once");
        // no app resume, no failure: nothing is closed
        require(readBlock(2, block, kBlock, 0) == (s32)kBlock, "second file again");
        appResumeGeneration = 2;
        noteResume();
        require(readBlock(2, block, kBlock, 0) == (s32)kBlock, "reads after a second app resume");
        bool still = false;
        for (auto& slot : sOpenFiles) if (slot.fd >= 0 && slot.entry == 2) still = true;
        require(still, "no failure: the descriptor was never closed");
        unlink(sFst[2].hostPath.c_str());
    }

    // (issue7) Transient ENOENT during a resume window (SD2Vita / ux0: remounting after sleep/Home) IS retried and recovers,
    // whereas a vanished file outside the resume window still fails immediately without waiting (checked above).
    {
        for (auto& slot : sOpenFiles) if (slot.fd >= 0) { close(slot.fd); slot.fd = -1; }
        unlink(sFst[5].hostPath.c_str());
        sFst[5].size = (s64)kBlock;
        sReopenDelayMs[0] = 0; sReopenDelayMs[1] = 40; sReopenDelayMs[2] = 40; sReopenDelayMs[3] = 400;
        resumeGeneration = 9;
        noteResume();
        require(recentResume(), "resume window active for transient ENOENT test");
        std::thread remount([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            writeStream(sFst[5].hostPath, kBlock);
        });
        const unsigned recBefore = sReopenRecovered;
        memset(block, 0xCC, sizeof block);
        const s32 got = readBlock(5, block, kBlock, 0);
        remount.join();
        require(got == (s32)kBlock && blockMatches(block, kBlock, 0), "transient ENOENT during resume window recovers once storage remounts");
        require(sReopenRecovered == recBefore + 1, "transient ENOENT recovery counted");
        for (auto& d : sReopenDelayMs) d = 0;
        unlink(sFst[5].hostPath.c_str());
        sResumeNs = 0;
    }

    // (issue7) Unexpected short pread() before known FST EOF (stale fd returning 0 bytes from /dev/null) triggers reopen and reread
    // instead of silently zero-filling BGM/archive buffers.
    {
        dropOpenFile(5);
        dropReadCaches();
        writeStream(sFst[5].hostPath, kBlock * 2);
        sFst[5].size = (s64)(kBlock * 2);
        require(readBlock(5, block, kBlock, 0) == (s32)kBlock, "entry 5 cached");
        int nullFd = open("/dev/null", O_RDONLY);
        require(nullFd >= 0, "/dev/null opened");
        for (auto& slot : sOpenFiles) if (slot.fd >= 0 && slot.entry == 5) { dup2(nullFd, slot.fd); }
        close(nullFd);
        const unsigned recBefore = sReopenRecovered;
        memset(block, 0xCC, sizeof block);
        const s32 got = readBlock(5, block, kBlock, kBlock);
        require(got == (s32)kBlock && blockMatches(block, kBlock, kBlock), "unexpected short pread before known FST EOF reopens and rereads real bytes");
        require(sReopenRecovered == recBefore + 1, "unexpected short pread recovery counted");
        dropOpenFile(5);
        unlink(sFst[5].hostPath.c_str());
    }

    // (issue7, C2) Persistent short read on retry 1 inside rereadAfterFailure must keep retrying along the backoff ladder
    // instead of returning 0 bytes and zero-filling the buffer.
    {
        dropOpenFile(5);
        dropReadCaches();
        writeStream(sFst[5].hostPath, kBlock * 2);
        sFst[5].size = (s64)(kBlock * 2);
        require(readBlock(5, block, kBlock, 0) == (s32)kBlock, "entry 5 cached for retry-short test");
        // Truncate file to 0 bytes so both the initial pread and retry 1 (0 ms) see 0 bytes before known FST size,
        // then restore real bytes after 40 ms so retry 2 succeeds.
        require(truncate(sFst[5].hostPath.c_str(), 0) == 0, "truncate entry 5 to 0 bytes");
        sReopenDelayMs[0] = 0; sReopenDelayMs[1] = 80; sReopenDelayMs[2] = 80; sReopenDelayMs[3] = 200;
        std::thread restore([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            writeStream(sFst[5].hostPath, kBlock * 2);
        });
        const unsigned recBefore = sReopenRecovered;
        memset(block, 0xCC, sizeof block);
        const s32 got = readBlock(5, block, kBlock, kBlock);
        restore.join();
        require(got == (s32)kBlock && blockMatches(block, kBlock, kBlock), "rereadAfterFailure retries past short-read attempt 1 and returns real bytes");
        require(sReopenRecovered == recBefore + 1, "retry-short recovery counted");
        for (auto& d : sReopenDelayMs) d = 0;
        dropOpenFile(5);
        unlink(sFst[5].hostPath.c_str());
    }

    // (issue7, C3) Sequential read-ahead must NOT cache a short/zero-filled block when the underlying fd yields short bytes.
    {
        dropOpenFile(5);
        dropReadCaches();
        writeStream(sFst[5].hostPath, kBlock * 3);
        sFst[5].size = (s64)(kBlock * 3);
        require(readBlock(5, block, kBlock, 0) == (s32)kBlock, "read-ahead block 0");
        // Replace cached fd with a truncated 2-block file so block 1 succeeds while sequential read-ahead of block 2 returns 0 bytes.
        const std::string shortPath = std::string(root) + "/short_ra.bin";
        writeStream(shortPath, kBlock * 2);
        int shortFd = open(shortPath.c_str(), O_RDONLY);
        require(shortFd >= 0, "open short_ra.bin");
        for (auto& slot : sOpenFiles) if (slot.fd >= 0 && slot.entry == 5) { dup2(shortFd, slot.fd); }
        close(shortFd);
        require(readBlock(5, block, kBlock, kBlock) == (s32)kBlock && blockMatches(block, kBlock, kBlock), "read block 1 triggers read-ahead of block 2");
        // Because block 2's read-ahead returned 0 < expected, sRa must NOT have cached a zero-filled block 2,
        // and the stale fd must have been dropped so reading block 2 reopens the real 3-block file!
        require(sRa.Find(5, kBlock * 2, kBlock) < 0, "short read-ahead block NOT cached in sRa");
        memset(block, 0xCC, sizeof block);
        require(readBlock(5, block, kBlock, kBlock * 2) == (s32)kBlock && blockMatches(block, kBlock, kBlock * 2), "block 2 read from real file without zero-fill");
        dropOpenFile(5);
        unlink(shortPath.c_str());
        unlink(sFst[5].hostPath.c_str());
    }

    for (auto& slot : sOpenFiles) if (slot.fd >= 0) { close(slot.fd); slot.fd = -1; }
    unlink(sFst[4].hostPath.c_str());
    for (unsigned i = 1; i <= 3; ++i) unlink(sFst[i].hostPath.c_str());
    rmdir(root);
    std::printf("PASS: stream continues after taken-away descriptors; late open retried; vanished file not retried; resume drops caches (%u recoveries)\n", sReopenRecovered);
}
