// GXV_FRAMECAP / GXV_FRAMEREPLAY, part A (included by vgx_galaxy.cpp inside its anonymous namespace, before the render thread): the state the
// front end's and the back end's hooks share. Diagnostic builds only (PORT_RUNTIME_DIAGNOSTICS); the quiet build does not include this.
// The engine itself is in vgx_galaxy_fcap_b.inc.
namespace fcap {
std::atomic<uint64_t> g_pictures{0};   // display copies the front end has seen (the "picture number" of GXV_FRAMECAP)
vgx::stats::Frame g_lastFs{};          // the counters of the last picture (front end thread)
std::atomic<bool> g_replayOn{false};   // a replay is running: the back end records its frames' times
std::atomic<bool> g_hashArm{false};    // the next job the back end takes: hash its picture
std::atomic<uint32_t> g_hashSeq{0};
std::atomic<uint64_t> g_hashValue{0};
std::atomic<uint32_t> g_hashW{0}, g_hashH{0};
// The back end's samples of a replay (render thread appends, the replay thread reads after it has drained the queue). Reserved once at the start.
// cpuUs: the Vita's thread CPU clock (runClocks) is brought up to date only when the thread leaves its core, so a read taken right after the frame
// is stale (zeros and lumps). The back end sleeps between replay frames (the replay waits for each to finish), so its clock is exact when it wakes:
// the frame's CPU time is the difference between the reads taken at the start of this frame and at the start of the next one.
struct BackSample { uint32_t wallUs, cpuUs; };
std::vector<BackSample> g_back;
bool g_gpuInit = false, g_gpuOk = false;
uint32_t g_backCap = 0;
int64_t g_backPrevCpu = -1;

// The front end's counters at each display copy (front end thread). g_copyRec: a capture or a replay run is collecting them.
std::vector<vgx::stats::Frame> g_copies;
bool g_copyRec = false;
inline void OnCopy(const vgx::stats::Frame& fs) {
    g_lastFs = fs;
    if (__builtin_expect(g_copyRec, 0) && g_copies.size() < 64) g_copies.push_back(fs);
}
struct CopySum { uint64_t n = 0, draws = 0, prims = 0, verts = 0, tris = 0; };
CopySum SumCopies() {
    CopySum t;
    for (const vgx::stats::Frame& f : g_copies) { ++t.n; t.draws += f.drawCalls; t.prims += f.prims; t.verts += f.verts; t.tris += f.tris; }
    return t;
}

// Render thread, around a frame's execution.
inline int64_t BackBegin(int64_t* cpu) {
    if (!g_replayOn.load(std::memory_order_relaxed)) return 0;
    *cpu = port_thread_cpu_us();
    if (g_backPrevCpu >= 0 && !g_back.empty() && *cpu >= g_backPrevCpu) g_back.back().cpuUs = static_cast<uint32_t>(*cpu - g_backPrevCpu);
    g_backPrevCpu = *cpu;
    return port_host_time_ns();
}
inline void BackEnd(int64_t t0, int64_t) {
    if (!t0) return;
    if (!g_gpuInit) { g_gpuInit = true; g_gpuOk = vgx::autoq::clock::ReplayGpuStart(); }
    if (g_back.size() < g_backCap) g_back.push_back({static_cast<uint32_t>((port_host_time_ns() - t0) / 1000), 0u});
}
inline bool TakeHash() { return g_hashArm.exchange(false, std::memory_order_acq_rel); }
void OnPixels(const std::vector<uint8_t>& px, int w, int h) {
    uint64_t hash = vgx::framecap::Fnv64(nullptr, 0);
    const size_t row = static_cast<size_t>(w) * 4;
    for (int y = 0; y < h; ++y) { // the picture without its alpha (the EFB's alpha is not part of what is shown)
        const uint8_t* p = px.data() + static_cast<size_t>(y) * row;
        for (int x = 0; x < w; ++x) {
            const uint8_t rgb[3] = {p[x * 4], p[x * 4 + 1], p[x * 4 + 2]};
            hash = vgx::framecap::Fnv64(rgb, 3, hash);
        }
    }
    g_hashValue.store(hash, std::memory_order_relaxed);
    g_hashW.store(static_cast<uint32_t>(w), std::memory_order_relaxed);
    g_hashH.store(static_cast<uint32_t>(h), std::memory_order_relaxed);
    g_hashSeq.fetch_add(1, std::memory_order_release);
}
} // namespace fcap
