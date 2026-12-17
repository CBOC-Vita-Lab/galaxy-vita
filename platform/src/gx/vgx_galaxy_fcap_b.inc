// GXV_FRAMECAP / GXV_FRAMEREPLAY, part B (included by vgx_galaxy.cpp inside its anonymous namespace, before PlayerMain): the capture trigger
// and writer, and the replay laboratory. Diagnostic builds only. The file format and the memory map are vgx_framecap.h; the register state
// and the recorder vgx_framecap_fe.h.
//
//   Capture (the front end's thread, "vgx-player"):
//     GXV_FRAMECAP=<n>        capture the n-th picture (display copy) the front end sees
//     GXV_FRAMECAP_COMBO=1    also: L + R + Triangle + Circle held together arms a capture of the next picture (Vita; not L+R+Select)
//     GXV_FRAMECAP_FILE=1     also: a file <dir>/trigger (any content) arms one and is deleted
//     GXV_FRAMECAP_NAME=<s>   the folder name (default p<picture>); GXV_FRAMECAP_DIR (default ux0:data/smg/framecap, host ./framecap)
//     GXV_FRAMECAP_MB=<n>     the most guest memory kept (default 24); GXV_FRAMECAP_ARRAY_KB=<n> the most read of one vertex array (default 256)
//   Output: <dir>/<name>/frame.gxfc
//
//   Replay: GXV_FRAMEREPLAY=<folder or file> boots the renderer without the game (port_boot stops before the guest starts) and feeds the picture
//     through the front end (this thread), the back end and the GPU:
//     GXV_FRAMEREPLAY_RUNS=<n> timed runs (default 300), GXV_FRAMEREPLAY_WARM=<n> runs before them that are not counted (default 20),
//     GXV_FRAMEREPLAY_TAG=<s> names the result (<folder>/result-<tag>.txt and "framereplay:" lines in the log), GXV_FRAMEREPLAY_EXIT=0 keeps the
//     picture running on the screen afterwards. Set GXV_AUTOQ_LEVEL=<rung> so the quality controller does not move the picture's size.
#include <cstdarg>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__vita__)
#include <psp2/ctrl.h>
#endif
extern char** environ;

namespace fcap {
using vgx::framecap::Capture;
using vgx::framecap::Recorder;
using vgx::framecap::Replay;
using vgx::framecap::Series;

std::string BaseDir() {
    const char* d = getenv("GXV_FRAMECAP_DIR");
    if (d && *d) return d;
#if defined(__vita__)
    return "ux0:data/smg/framecap";
#else
    return "framecap";
#endif
}
void MakeDir(const std::string& p) { mkdir(p.c_str(), 0777); }

// ------------------------------------------------------------------------------------------------ capture
struct CapState {
    int mode = 0;            // 0 nothing armed, 1 armed (waiting for the picture), 2 recording
    uint64_t target = 0;     // the picture (display copy number) the capture ends with
    Recorder* rec = nullptr;
    std::string name;
    bool combo = false, file = false;
    int64_t quietUntilNs = 0;
    uint64_t seen = 0;
} g_cap;

void Arm(uint64_t target, const char* why) {
    g_cap.target = target;
    g_cap.mode = 1;
    const char* n = getenv("GXV_FRAMECAP_NAME");
    char b[48];
    std::snprintf(b, sizeof b, "p%llu", static_cast<unsigned long long>(target));
    g_cap.name = n && *n ? n : b;
    port_log_summary("framecap: armed by %s: picture %llu (now at %llu) -> %s/%s", why, static_cast<unsigned long long>(target),
                     static_cast<unsigned long long>(g_pictures.load(std::memory_order_relaxed)), BaseDir().c_str(), g_cap.name.c_str());
}

void CaptureInit() {
    const long n = vgx::EnvInt("GXV_FRAMECAP", 0);
    g_cap.combo = vgx::EnvInt("GXV_FRAMECAP_COMBO", 0) != 0;
    g_cap.file = vgx::EnvInt("GXV_FRAMECAP_FILE", 0) != 0;
    if (n > 0) Arm(static_cast<uint64_t>(n), "GXV_FRAMECAP");
    if (g_cap.combo || g_cap.file)
        port_log_summary("framecap: triggers:%s%s (L+R+Triangle+Circle / the file %s/trigger)", g_cap.combo ? " button combo" : "", g_cap.file ? " trigger file" : "", BaseDir().c_str());
}

__attribute__((noinline, cold)) void BeginCapture() {
    const uint64_t mb = static_cast<uint64_t>(std::max<long>(1, vgx::EnvInt("GXV_FRAMECAP_MB", 32)));
    const uint32_t arrayCap = static_cast<uint32_t>(std::max<long>(1, vgx::EnvInt("GXV_FRAMECAP_ARRAY_KB", 2048))) * 1024u;
    g_cap.rec = new Recorder(mb << 20, arrayCap);
    g_cap.rec->Begin();
    g_cap.mode = 2;
    g_copies.clear();
    g_copyRec = true;
    port_log_summary("framecap: recording from picture %llu (budget %llu MiB, one vertex array at most %u KiB)", static_cast<unsigned long long>(g_pictures.load()),
                     static_cast<unsigned long long>(mb), arrayCap / 1024u);
}

__attribute__((noinline, cold)) void FinishCapture(bool abandon) {
    Recorder* rec = g_cap.rec;
    g_cap.rec = nullptr;
    g_cap.mode = 0;
    g_cap.quietUntilNs = port_host_time_ns() + 3000000000ll;
    g_copyRec = false;
    const CopySum live = SumCopies();
    Capture& c = rec->Finish();
    if (abandon) {
        port_log_summary("framecap: abandoned (the stream passed the limit)");
        delete rec;
        return;
    }
    c.SetMeta("format", "1");
    c.SetMeta("name", g_cap.name);
    c.SetMeta("picture", std::to_string(g_cap.target));
    c.SetMeta("efb", std::to_string(c.state.efbW) + "x" + std::to_string(c.state.efbH));
    // The counters of every display copy the captured stream made (normally one; a stream with several pictures in it says so): the replay's sum is judged against these.
    c.SetMeta("live_copies", std::to_string(live.n));
    c.SetMeta("live_draws", std::to_string(live.draws));
    c.SetMeta("live_prims", std::to_string(live.prims));
    c.SetMeta("live_verts", std::to_string(live.verts));
    c.SetMeta("live_tris", std::to_string(live.tris));
    for (size_t i = 0; i < g_copies.size() && i < 8; ++i) c.SetMeta("live_copy" + std::to_string(i), std::to_string(g_copies[i].drawCalls) + "/" + std::to_string(g_copies[i].prims));
    c.SetMeta("live_streams", std::to_string(g_lastFs.streams));
#if defined(__vita__)
    c.SetMeta("platform", "vita");
#else
    c.SetMeta("platform", "host");
#endif
    for (char** e = environ; e && *e; ++e) // the switches the picture was made under (replay logs them next to its result)
        if (!std::strncmp(*e, "GXV_", 4) || !std::strncmp(*e, "PETARI_", 7)) {
            const char* eq = std::strchr(*e, '=');
            if (eq) c.SetMeta(std::string("env.") + std::string(*e, static_cast<size_t>(eq - *e)), eq + 1);
        }
    const std::string dir = BaseDir() + "/" + g_cap.name;
    MakeDir(BaseDir());
    MakeDir(dir);
    const std::string path = dir + "/frame.gxfc";
    bool ok = false;
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::setvbuf(f, nullptr, _IOFBF, 1u << 20);
        vgx::framecap::FileWriter w(f);
        ok = vgx::framecap::Write(c, w);
        ok = std::fclose(f) == 0 && ok;
    }
    port_log_summary("framecap: picture %llu %s %s: %s bytes of stream in %s chunks, %s ranges (%s bytes of memory; %s array reads capped at %s KiB, %s dropped over budget), "
                     "live counters over %llu display copies: %llu draws %llu prims %llu verts",
                     static_cast<unsigned long long>(g_cap.target), ok ? "written to" : "NOT WRITTEN to", path.c_str(), c.Meta("stream_bytes").c_str(), c.Meta("stream_chunks").c_str(),
                     c.Meta("ranges").c_str(), c.Meta("memory_bytes").c_str(), c.Meta("array_capped").c_str(), std::to_string(vgx::EnvInt("GXV_FRAMECAP_ARRAY_KB", 2048)).c_str(),
                     c.Meta("dropped_over_budget").c_str(), static_cast<unsigned long long>(live.n), static_cast<unsigned long long>(live.draws), static_cast<unsigned long long>(live.prims),
                     static_cast<unsigned long long>(live.verts));
    port_log_flush();
    delete rec;
}

// The front end thread, before / after each ProcessStream call.
inline void Before() {
    if (__builtin_expect(g_cap.mode != 1, 1)) return;
    if (g_pictures.load(std::memory_order_relaxed) + 1 >= g_cap.target) BeginCapture();
}
__attribute__((noinline, cold)) void PollTriggers() {
    if (port_host_time_ns() < g_cap.quietUntilNs) return;
    const uint64_t now = g_pictures.load(std::memory_order_relaxed);
#if defined(__vita__)
    if (g_cap.combo) {
        SceCtrlData d;
        std::memset(&d, 0, sizeof d);
        constexpr unsigned kMask = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_TRIANGLE | SCE_CTRL_CIRCLE;
        if (sceCtrlPeekBufferPositive(0, &d, 1) > 0 && (d.buttons & kMask) == kMask) { Arm(now + 1, "button combo"); return; }
    }
#endif
    if (g_cap.file) {
        const std::string t = BaseDir() + "/trigger";
        if (FILE* f = std::fopen(t.c_str(), "rb")) {
            std::fclose(f);
            std::remove(t.c_str());
            Arm(now + 1, "trigger file");
        }
    }
}
inline void After(const uint8_t* p, uint32_t used) {
    if (g_cap.mode == 2) {
        g_cap.rec->Chunk(p, used);
        if (g_pictures.load(std::memory_order_relaxed) >= g_cap.target) FinishCapture(false);
        else if (g_cap.rec->StreamBytes() > (64u << 20)) FinishCapture(true);
        return;
    }
    if (g_cap.mode == 0 && (g_cap.combo || g_cap.file)) {
        const uint64_t now = g_pictures.load(std::memory_order_relaxed);
        if (now != g_cap.seen) {
            g_cap.seen = now;
            if ((now & 15u) == 0) PollTriggers();
        }
    }
}

// ------------------------------------------------------------------------------------------------ replay
bool ReplayWanted() {
    static const bool on = [] { const char* e = getenv("GXV_FRAMEREPLAY"); return e && *e; }();
    return on;
}

struct Arena { uint8_t* base = nullptr; size_t size = 0, used = 0; };
uint8_t* ArenaAlloc(void* user, uint32_t, uint32_t len) {
    Arena& a = *static_cast<Arena*>(user);
    const size_t at = (a.used + 63) & ~static_cast<size_t>(63);
    if (!a.base || at + len > a.size) return nullptr;
    a.used = at + len;
    return a.base + at;
}
vgx::framecap::AddrMap* g_map = nullptr;
const uint8_t* ReplayResolve(uint32_t addr, uint32_t* avail) { return g_map->Resolve(addr, avail); }
void NoFinish() {}
void NoToken(uint16_t, bool) {}

void Drain() { // the back end has executed everything the front end handed over
    for (int i = 0; i < 4000; ++i) {
        {
            std::lock_guard<port::LwMutex> lk(sMtx);
            if (sJobs.empty() && sBackStage.load(std::memory_order_relaxed) == 0) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

[[noreturn]] void ReplayExit(int code) {
    port_log_flush();
#if defined(__vita__)
    sceKernelExitProcess(code);
    for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
#else
    _exit(code);
#endif
}

void SeriesFrom(Series& s, const std::vector<BackSample>& v, size_t from, size_t to, bool cpu) {
    for (size_t i = from; i < to && i < v.size(); ++i) s.Add(cpu ? v[i].cpuUs : v[i].wallUs);
}

[[noreturn]] void ReplayMain() {
    namespace fc = vgx::framecap;
    const char* want = getenv("GXV_FRAMEREPLAY");
    std::string path = want;
    const bool isFile = path.size() > 5 && path.compare(path.size() - 5, 5, ".gxfc") == 0;
    std::string dir = path;
    if (isFile) { const size_t sl = path.find_last_of('/'); dir = sl == std::string::npos ? "." : path.substr(0, sl); }
    else path += "/frame.gxfc";
    const long runs = std::max<long>(1, vgx::EnvInt("GXV_FRAMEREPLAY_RUNS", 300));
    const long warm = std::max<long>(0, vgx::EnvInt("GXV_FRAMEREPLAY_WARM", 20));
    const char* tagE = getenv("GXV_FRAMEREPLAY_TAG");
    const std::string tag = tagE && *tagE ? tagE : "run";
    const bool exitAfter = vgx::EnvInt("GXV_FRAMEREPLAY_EXIT", 1) != 0;
    std::vector<std::string> out;
    auto say = [&](const char* fmt, ...) {
        char b[1024];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(b, sizeof b, fmt, ap);
        va_end(ap);
        out.emplace_back(b);
        port_log_summary("%s", b);
    };
    auto fail = [&](const std::string& why) {
        port_log_summary("framereplay: FAILED: %s (%s)", why.c_str(), path.c_str());
        ReplayExit(2);
    };

    Replay* rp = new Replay();
    Arena arena;
    {   // the largest of the console's two RAM banks holds the picture's memory in place (the game does not run)
        size_t best = 0;
        for (unsigned i = 0;; ++i) {
            void *base = nullptr, *alias = nullptr;
            uint32_t physical = 0, size = 0;
            int kind = 0;
            if (!port_memory_region(i, &base, &alias, &physical, &size, &kind)) break;
            if (kind <= 1 && size > best) { best = size; arena.base = static_cast<uint8_t*>(base); arena.size = size; }
        }
    }
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) fail("cannot open the capture");
    std::setvbuf(f, nullptr, _IOFBF, 1u << 20);
    {
        fc::FileReader fr(f);
        const std::string why = fc::Read(rp->cap, fr, &ArenaAlloc, &arena);
        std::fclose(f);
        if (!why.empty()) fail(why);
    }
    if (!vgx::HaveGuestRam() && arena.base) vgx::hle::RegisterGuestRam(arena.base, static_cast<uint32_t>(arena.used));
    rp->Prepare();
    g_map = &rp->map;
    {   // the front end reads the capture's memory, and the game's interrupts do not exist
        vgx::GuestHooks h = vgx::Hooks();
        h.resolve = &ReplayResolve;
        h.peFinish = &NoFinish;
        h.peToken = &NoToken;
        vgx::SetGuestHooks(h);
    }
    {   // the back end up
        std::unique_lock<port::LwMutex> lk(sMtx);
        sCv.wait(lk, [] { return sStarted; });
        if (!sStartOk) fail("the back end did not start");
    }
    const bool rungFixed = getenv("GXV_AUTOQ_LEVEL") != nullptr;
    say("framereplay: info capture=%s picture=%s name=%s platform=%s efb=%s stream_bytes=%s chunks=%s ranges=%s memory_bytes=%s array_capped=%s", path.c_str(),
        rp->cap.Meta("picture").c_str(), rp->cap.Meta("name").c_str(), rp->cap.Meta("platform").c_str(), rp->cap.Meta("efb").c_str(), rp->cap.Meta("stream_bytes").c_str(),
        rp->cap.Meta("stream_chunks").c_str(), rp->cap.Meta("ranges").c_str(), rp->cap.Meta("memory_bytes").c_str(), rp->cap.Meta("array_capped").c_str());
    say("framereplay: info tag=%s runs=%ld warm=%ld autoq_level=%s arena_in_ram=%s", tag.c_str(), runs, warm, rungFixed ? getenv("GXV_AUTOQ_LEVEL") : "NOT SET (the controller may move the picture's size)",
        arena.base && arena.used ? "yes" : "no");
    for (char** e = environ; e && *e; ++e)
        if (!std::strncmp(*e, "GXV_", 4) && std::strncmp(*e, "GXV_FRAMEREPLAY", 15) != 0 && std::strncmp(*e, "GXV_FRAMECAP", 12) != 0) say("framereplay: env %s", *e);

    const long detN = std::max<long>(2, vgx::EnvInt("GXV_FRAMEREPLAY_DETERM", 5));   // hashed warm runs at the end: the determinism check
    g_backCap = static_cast<uint32_t>(1 + warm + runs + detN + 16);
    g_back.reserve(g_backCap);
    g_replayOn.store(true, std::memory_order_release);

    int64_t tRun0 = 0, t0 = 0, wallUs = 0, preludeUs = 0;
    auto process = [](const uint8_t* p, uint32_t n) -> uint32_t {
        vgx::workload::Scope observation(vgx::workload::FrontSample, vgx::workload::SampleProcess());
        return vgx::ProcessStream(p, n, false);
    };
    auto timed = [&](bool begin) {
        if (begin) { t0 = port_host_time_ns(); preludeUs = (t0 - tRun0) / 1000; }
        else wallUs = (port_host_time_ns() - t0) / 1000;
    };
    auto nap = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    // The GPU's frame for the run just made: the timers report a frame some time after the back end is done with it, so wait for it (a run with no
    // sample in 250 ms is counted as missing; eight missing in a row switch the wait off).
    struct GpuRun { bool have = false; vgx::autoq::clock::ReplaySample s{}; };
    unsigned gpuMiss = 0, gpuMissRow = 0;
    bool gpuWait = true;
    auto gpuTake = [&]() -> GpuRun {
        GpuRun r;
        if (!g_gpuOk || !gpuWait) return r;
        for (int i = 0; i < 250; ++i) {
            if (vgx::autoq::clock::ReplayGpuTake(&r.s)) { r.have = true; gpuMissRow = 0; return r; }
            nap(1);
        }
        ++gpuMiss;
        if (++gpuMissRow >= 8) gpuWait = false;
        return r;
    };
    uint32_t hashW = 0, hashH = 0;
    struct RunOut { uint64_t wallUs = 0, cpuUs = 0, preludeUs = 0; GpuRun gpu; CopySum copies; bool whole = true; };
    // One isolated run: the back end is idle and the GPU has finished the previous frame before it starts (no queue back-pressure, no vblank wait in
    // the front end's time); the thread CPU clock is read after the thread has left its core (a nap), when it is exact.
    auto oneRun = [&](uint64_t* hashOut, bool* hashOk) -> RunOut {
        RunOut o;
        Drain();
        if (g_gpuOk) { vgx::autoq::clock::ReplaySample drop; while (vgx::autoq::clock::ReplayGpuTake(&drop)) {} }
        nap(2);
        uint32_t seq = 0;
        if (hashOut) { seq = g_hashSeq.load(std::memory_order_acquire); g_hashArm.store(true, std::memory_order_release); }
        g_copies.clear();
        g_copyRec = true;
        const int64_t cpu0 = port_thread_cpu_us();
        tRun0 = port_host_time_ns();
        o.whole = rp->Run(process, timed);
        g_copyRec = false;
        nap(1);
        const int64_t cpu1 = port_thread_cpu_us();
        o.wallUs = static_cast<uint64_t>(wallUs);
        o.preludeUs = static_cast<uint64_t>(preludeUs);
        o.cpuUs = cpu1 >= cpu0 ? static_cast<uint64_t>(cpu1 - cpu0) : 0;
        o.copies = SumCopies();
        Drain();
        o.gpu = gpuTake();
        if (hashOut) {
            for (int i = 0; i < 2500 && g_hashSeq.load(std::memory_order_acquire) == seq; ++i) nap(2);
            *hashOk = g_hashSeq.load(std::memory_order_acquire) != seq;
            *hashOut = g_hashValue.load(std::memory_order_relaxed);
            hashW = g_hashW.load(std::memory_order_relaxed);
            hashH = g_hashH.load(std::memory_order_relaxed);
        }
        return o;
    };
    Series feWall, feCpu, fePre, gpu, gpuSpan;
    unsigned cpuZero = 0, gpuPartial = 0, cut = 0;
    uint64_t hashFirst = 0;
    bool hashFirstOk = false;
    std::vector<uint64_t> detHash;
    bool detOk = true;
    CopySum coldCopies, lastCopies;
    port_log_summary("framereplay: starting (1 cold + %ld warm-up + %ld timed + %ld hashed runs, each isolated)", warm, runs, detN);
    {   // run 0: cold (shaders, textures, caches), and its picture
        RunOut o = oneRun(&hashFirst, &hashFirstOk);
        coldCopies = o.copies;
        if (!o.whole) ++cut;
    }
    for (long r = 0; r < warm + runs; ++r) {
        RunOut o = oneRun(nullptr, nullptr);
        if (!o.whole) ++cut;
        if (r < warm) continue;
        feWall.Add(static_cast<double>(o.wallUs));
        feCpu.Add(static_cast<double>(o.cpuUs));
        fePre.Add(static_cast<double>(o.preludeUs));
        if (o.cpuUs == 0) ++cpuZero;
        if (o.gpu.have) {
            if (o.gpu.s.scenes != 0 && o.gpu.s.timed == o.gpu.s.scenes) { gpu.Add(o.gpu.s.busyUs); gpuSpan.Add(o.gpu.s.spanUs); }
            else ++gpuPartial;
        }
    }
    for (long r = 0; r < detN; ++r) {
        uint64_t h = 0;
        bool ok = false;
        RunOut o = oneRun(&h, &ok);
        if (!o.whole) ++cut;
        detOk = detOk && ok;
        detHash.push_back(h);
        lastCopies = o.copies;
    }
    g_replayOn.store(false, std::memory_order_release);
    Drain();
    const uint64_t hashLast = detHash.empty() ? 0 : detHash.back();

    Series beWall, beCpu;
    const size_t from = 1 + static_cast<size_t>(warm), to = from + static_cast<size_t>(runs);
    SeriesFrom(beWall, g_back, from, to, false);
    SeriesFrom(beCpu, g_back, from, to, true);
    auto num = [&](const std::string& key) { return static_cast<unsigned long long>(std::strtoull(rp->cap.Meta(key, "0").c_str(), nullptr, 10)); };
    // The warm run is the one to judge. Compared as sums over every display copy the stream made (a captured stream can hold more than one picture);
    // draw calls are informational (batching and caches may merge draws).
    const unsigned long long liveCopies = rp->cap.Meta("live_copies", "1") == "0" ? 1ull : num("live_copies") ? num("live_copies") : 1ull;
    const bool same = lastCopies.n == liveCopies && lastCopies.prims == num("live_prims") && lastCopies.verts == num("live_verts") && lastCopies.tris == num("live_tris");
    say("framereplay: fidelity live copies=%llu draws=%llu prims=%llu verts=%llu tris=%llu replay copies=%llu draws=%llu prims=%llu verts=%llu tris=%llu (cold run: copies=%llu prims=%llu) %s", liveCopies,
        num("live_draws"), num("live_prims"), num("live_verts"), num("live_tris"), static_cast<unsigned long long>(lastCopies.n), static_cast<unsigned long long>(lastCopies.draws),
        static_cast<unsigned long long>(lastCopies.prims), static_cast<unsigned long long>(lastCopies.verts), static_cast<unsigned long long>(lastCopies.tris),
        static_cast<unsigned long long>(coldCopies.n), static_cast<unsigned long long>(coldCopies.prims),
        same ? "SAME" : "DIFFERENT (see the copies counts first: a different number of display copies means the stream holds more or less than the live picture's; then array_capped in the info line)");
    {
        std::string hs;
        std::vector<uint64_t> d = detHash;
        char b[24];
        for (uint64_t h : detHash) { std::snprintf(b, sizeof b, "%s%016llx", hs.empty() ? "" : ",", static_cast<unsigned long long>(h)); hs += b; }
        std::sort(d.begin(), d.end());
        const size_t distinct = d.empty() ? 0 : static_cast<size_t>(std::unique(d.begin(), d.end()) - d.begin());
        say("framereplay: determinism warm_hashes=%s runs=%u distinct=%u %s", hs.c_str(), static_cast<unsigned>(detHash.size()), static_cast<unsigned>(distinct), !detOk ? "NO PICTURE READ BACK" : (distinct == 1 ? "STABLE" : "UNSTABLE"));
    }
    say("framereplay: hash first=%016llx last=%016llx size=%ux%u %s", static_cast<unsigned long long>(hashFirst), static_cast<unsigned long long>(hashLast), hashW, hashH,
        !hashFirstOk || !detOk ? "NO PICTURE READ BACK" : (hashFirst == hashLast ? "stable" : "first and last differ"));
    say("framereplay: note fe_cpu_zero_samples=%u gpu_missing=%u gpu_partial=%u gpu_wait=%s runs_cut=%u (fe_prelude_us is the register prelude, inside fe_cpu_us but not in fe_wall_us; be_wall_us includes the swap's wait for the display)", cpuZero,
        gpuMiss, gpuPartial, gpuWait && g_gpuOk ? "on" : (g_gpuOk ? "switched off after 8 misses" : "no GPU timers"), cut);
    say("%s", fePre.Line("fe_prelude_us").c_str());
    say("%s", feWall.Line("fe_wall_us").c_str());
    say("%s", feCpu.Line("fe_cpu_us").c_str());
    say("%s", beWall.Line("be_wall_us").c_str());
    say("%s", beCpu.Line("be_cpu_us").c_str());
    say("%s", gpu.Line("gpu_us").c_str());
    say("%s", gpuSpan.Line("gpu_span_us").c_str());
    say("framereplay: done (back end frames recorded %u, GPU samples %u)", static_cast<unsigned>(g_back.size()), static_cast<unsigned>(gpu.N()));
    {
        const std::string rf = dir + "/result-" + tag + ".txt";
        if (FILE* o = std::fopen(rf.c_str(), "w")) {
            for (const std::string& l : out) std::fprintf(o, "%s\n", l.c_str());
            std::fclose(o);
        }
    }
    if (exitAfter) ReplayExit(0);
    for (;;) rp->Run(process, timed);   // GXV_FRAMEREPLAY_EXIT=0: the picture stays on the screen
}
} // namespace fcap
