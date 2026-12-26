// The front-end split: see vgx_fesplit.h.
//
// The player thread writes operations into a chain of fixed-size chunks; the finishing thread reads them in order.
// An operation is a header word (type | payload words << 8) and its payload. The player publishes how many operations
// it has written (one atomic store per draw); the finishing thread publishes how many it has done. Chunks are recycled
// through a small pool. All waits have time limits (Vita3K has lost condition-variable wake-ups before; see
// vgx_galaxy.cpp RenderMain), so a lost wake-up costs at most a few milliseconds.
//
// Ownership while a frame is being built:
//   player:    the register state (g), the resolved state, keys, shader registries, textures, the display-list cache,
//              the frame's command list (with placeholders), its vertex arena (growth only while the finishing thread is idle),
//              everything else in the CmdBuf;
//   finishing: its copy of what the blocks are built from, its draw records, index and uniform arenas, and the bytes of the
//              vertices it was told to transform (the player does not touch them again in this frame).
// At the frame's end the player waits until the finishing thread has done everything, then takes its arenas.
#include "vgx_arena.h"
#include "vgx_fesplit.h"
#include "vgx_recsig.h"
#include "vgx_wake_plan.h"
#include "vgx_fepar.h"
#include "vgx_fixes.h"
#include "vgx_twocore.h"
#include "../../include/port/vita_lwcond.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <cstdarg>
#include <mutex>
#include <pthread.h>
#include <thread>
#include <vector>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif

extern "C" void port_log(const char* fmt, ...) __attribute__((weak, format(printf, 1, 2)));
extern "C" int64_t port_thread_cpu_us(void) __attribute__((weak));
// core3-38: the finishing thread's meter / yield cap when it is on the fourth core (vgx_galaxy.cpp; null in host tests): wake when it leaves its wait, checkpoint after each
// batch (it naps there when it has run ~1 ms in one piece: GXV_CORE3_YIELD), sleep before it blocks.
extern "C" void port_core3_finisher(int what) __attribute__((weak));
extern "C" int64_t port_host_time_ns(void) __attribute__((weak));

namespace vgx {
#if !defined(VGX_CLONE_B)
// FEGX-O2: defined in vgx_state.cpp (dirty row bitmasks updated at every XF matrix store site).
extern uint64_t g_mtxPosUnsent;
extern uint32_t g_mtxNrmUnsent;
extern uint64_t g_mtxPostUnsent;
#endif
namespace split {

bool g_on = false;
static std::vector<uint32_t> g_sigOut; // (GXV_REC_SIG) the words of the records FinishFrame handed over (vgx_recsig.h)
static std::vector<uint8_t> g_joinOut; // the join log of the frame FinishFrame finished (GXV_RIGIDMERGE_DLLEARN)

namespace {

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
__attribute__((format(printf, 1, 2))) void Log(const char* fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (port_log) port_log("%s", line);
    else std::fprintf(stderr, "%s\n", line);
}
int64_t NowNs() {
    if (port_host_time_ns) return port_host_time_ns();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

enum : uint32_t { OP_NEXT = 1, OP_SETFS, OP_SETVS, OP_PROJ, OP_MTX, OP_LIGHT, OP_TEV, OP_STATE, OP_JOB, OP_XFORM, OP_JOBS,
                  OP_SETFSK, OP_SETVSK, OP_SETFSID, OP_SETVSID, // (these four: GXV_FECUT_KEYID, see SendFs)
                  OP_COPY,   // (GXV_SPLIT_COPY: a display-list cache entry's vertices into the arena, see Copy)
                  OP_CALL }; // (GXV_FE_PARALLEL: a function of the player's with words of its own, see Call: vgx_fepar.h)
constexpr uint32_t kChunkWords = 1u << 14; // 64 KiB; the largest operation (a full matrix palette) is 626 words
// GXV_SPLIT_CHUNK=<KiB> (read once; 4..64, default 64: as before): how much of a chunk is used. A chunk the finishing thread has read is the next one the player writes (TakeChunk
// takes the last one given back), so with a small part used both threads work in the same few KiB of the shared cache; with all of it a picture's operations go through lines last
// used half a picture ago. The operations and their order are the same. More chunks (64 KiB each all the same) when the finishing thread falls behind.
// (a plain word, set before the first chunk is taken, not a VGX_KNOB: Begin is inlined into the hottest functions here, and a branch more would cost them their profile counts)
uint32_t g_chunkWords = kChunkWords;
struct Chunk {
    uint32_t w[kChunkWords];
    Chunk* next = nullptr;
};
static_assert(sizeof(FsKey) % 4 == 0 && sizeof(VsKey) % 4 == 0 && sizeof(DrawJob) % 4 == 0, "keys and jobs travel as words");
static_assert(sizeof(RenderState) == 44 && sizeof(TexBind) == 12, "render state / texture bindings travel as words");
constexpr uint32_t kTexWords = 8 * sizeof(TexBind) / 4; // (8 bindings; 24 words: GXV_LODBIAS_SAMPLER made a binding 12 bytes)
constexpr uint32_t kJobWords = sizeof(DrawJob) / 4;

int g_mode = -1;  // GXV_SPLIT
int g_core = 1;   // GXV_SPLIT_CORE
int g_pollUs = 0; // GXV_SPLIT_POLL_US
bool g_copy = false; // GXV_SPLIT_COPY
void (*g_threadInit)(int) = nullptr;
void (*g_threadTick)() = nullptr;  // (SetThreadTick)
bool g_started = false;

// (the objects the finishing thread waits on are never destroyed: it is detached and outlives static destruction at exit)
std::mutex& g_poolMtx = *new std::mutex;
std::vector<Chunk*>& g_pool = *new std::vector<Chunk*>;
Chunk* TakeChunk() {
#if defined(VGX_CLONE_B)
    return static_cast<Chunk*>(vgx2_take_chunk()); // (GXV_FE_TWOCORE: the second worker's chunks are the player's pool's)
#endif
    {
        std::lock_guard<std::mutex> lk(g_poolMtx);
        if (!g_pool.empty()) {
            Chunk* c = g_pool.back();
            g_pool.pop_back();
            c->next = nullptr;
            return c;
        }
    }
    return new Chunk();
}
void GiveChunk(Chunk* c) {
#if defined(VGX_CLONE_B)
    vgx2_give_chunk(c);
    return;
#endif
    std::lock_guard<std::mutex> lk(g_poolMtx);
    g_pool.push_back(c);
}

// ---- shared between the two threads (cache-line separated: player-written vs finisher-written)
alignas(64) std::atomic<uint32_t> g_published{0}; // operations the player has made visible
alignas(64) std::atomic<bool> g_aWaiting{false};
std::atomic<bool> g_framing{false};   // (GXV_SPLIT_POLL_US; written by the player) it is sending a frame's operations: the finishing thread polls
alignas(64) std::atomic<uint32_t> g_done{0};      // operations the finishing thread has done
alignas(64) std::atomic<bool> g_bSleeping{false};
std::atomic<bool> g_bBusyWait{false};
std::mutex& g_mtx = *new std::mutex;
std::condition_variable& g_cvB = *new std::condition_variable;
std::condition_variable& g_cvA = *new std::condition_variable;
#ifdef __vita__
// Direct Vita kernel binary semaphores (maxCount=1) replace heavy libpthread-embedded mutex+condvar
// signaling on the hot player/finisher wake paths (Strikers real-Vita proven win). Falls back to
// g_mtx/g_cv* if creation ever fails.
SceUID g_semA = -1;
SceUID g_semB = -1;
inline void SignalFinisher() {
    if (g_semB >= 0) {
        sceKernelSignalSema(g_semB, 1);
    } else {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_cvB.notify_all();
    }
}
inline void SignalPlayer() {
    if (g_semA >= 0) {
        sceKernelSignalSema(g_semA, 1);
    } else {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_cvA.notify_all();
    }
}
#else
inline void SignalFinisher() {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_cvB.notify_all();
}
inline void SignalPlayer() {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_cvA.notify_all();
}
#endif
std::atomic<int64_t> g_bCpuUs{0};     // the finishing thread's CPU time (now and then)
Chunk* g_firstChunk = nullptr;
// Who runs the operations: the finishing thread, in batches, or the player at a frame's end when the finishing thread is not
// running (it takes over what is left instead of waiting: never slower than the single-thread path for that part). Whoever
// holds g_busy owns the reader and the finishing state (F).
alignas(64) std::atomic<bool> g_busy{false};
struct Reader {
    Chunk* ch = nullptr;
    uint32_t pos = 0;
    uint32_t done = 0;
} g_rd;
std::atomic<uint32_t> g_stolen{0}; // operations the player ran itself (all frames; the perf line)
uint32_t RunUpTo(uint32_t target, uint32_t max); // (g_busy held) runs operations until `target` (at most `max`); returns how many

// ---- player side
Chunk* g_wr = nullptr;
uint32_t g_wrPos = 0;
uint32_t g_produced = 0;
uint32_t g_jobsSinceWake = 0;
bool g_phaseWakes = false;
WakePlan g_wakePlan;
uint32_t g_jobsSincePublish = 0;
// GXV_SPLIT_PUBLISH=<n> (read once; 1..16, default 8): jobs between two publications of the operations (1: after every job, as before).
// Wake (every 16 jobs) and Drain (frame end, arena growth) publish what is there in any case.
uint32_t PublishEvery() {
    const uint32_t n = static_cast<uint32_t>(VGX_KNOB([] {
        const long v = EnvInt("GXV_SPLIT_PUBLISH", 8);
        return static_cast<uint32_t>(v < 1 ? 1 : v > 16 ? 16 : v);
    }()));
    return n;
}
uint32_t g_jobs = 0; // this frame
// ---- GXV_FXJOIN=1: runs of jobs (the game's particles: one quad, one draw each)
// A dynamic job whose draw state is the one already sent (the OP_STATE it would send is a no-op) and whose job is the run's but for
// the places of its vertices, its bounds, its cover flag and its counts is not written as an OP_JOB of its own: it is added to the
// run, a few words, and the run goes out as one OP_JOBS when anything else must (any operation but a CPU transform, a publication,
// the frame's end, the arena's growth, a full run). The finishing thread makes of an OP_JOBS exactly the jobs it holds, in order,
// each through FinishDraw as an OP_JOB (the same records, indices and results: the output is the same by construction). The
// placeholders, the job numbers and GXV_SPLIT=2's shadow are per job as before. What moves is the CPU transforms (OP_XFORM) of the
// run's later draws: they go out before the run's jobs instead of between them. A transform writes the positions (and normals) of
// its own draw's vertices only, and a job reads no vertex (but for GXV_RIGIDMERGE's palette index in the w of its own draw's
// vertices, which no transform writes): the order between the two kinds does not change what either does.
// What it saves: per joined particle the job's ~20 words of operation stream (and their publication), and on the finishing
// thread the operation's dispatch and the OP_STATE test (about as many instructions on the player as before: the gain, if any, is
// the operation stream's stores and the finishing thread's reads; to be measured on the console).
//   GXV_FXJOIN=0 (default) every job as before;  =1 runs.  Read once.
uint32_t FxJoinMode() {
    const uint32_t m = static_cast<uint32_t>(VGX_KNOB(static_cast<uint32_t>(EnvInt("GXV_FXJOIN", 1))));
    return m;
}
constexpr uint32_t kRunMax = 32;  // jobs in one OP_JOBS at most
constexpr uint32_t kSubWords = 8; // per job of a run: first, vtxStart, exX|exY, exW|exH, vtxPtrLo, vtxPtrHi, count, idxCount | cover | prevIsDraw
struct JobRun {
    uint32_t n = 0;  // jobs held (0: no run)
    DrawJob base;    // the first job (its fields but those of SubOf are what the others must have)
    uint32_t sub[kRunMax][kSubWords];
} g_run;
uint64_t g_runJobs = 0, g_runOps = 0; // (counters: jobs that went out in runs of two or more, and those runs)
inline void SubOf(const DrawJob& j, uint32_t* w) {
    w[0] = j.first;
    w[1] = j.vtxStart;
    w[2] = static_cast<uint16_t>(j.exX) | (static_cast<uint32_t>(static_cast<uint16_t>(j.exY)) << 16);
    w[3] = static_cast<uint16_t>(j.exW) | (static_cast<uint32_t>(static_cast<uint16_t>(j.exH)) << 16);
    w[4] = j.vtxPtrLo;
    w[5] = j.vtxPtrHi;
    w[6] = j.count;
    w[7] = (j.idxCount & 0xFFFFu) | (static_cast<uint32_t>(j.cover) << 16) | (static_cast<uint32_t>(j.prevIsDraw) << 24);
}
inline void ApplySub(DrawJob& j, const uint32_t* w) {
    j.first = w[0];
    j.vtxStart = w[1];
    j.exX = static_cast<int16_t>(w[2] & 0xFFFFu); j.exY = static_cast<int16_t>(w[2] >> 16);
    j.exW = static_cast<int16_t>(w[3] & 0xFFFFu); j.exH = static_cast<int16_t>(w[3] >> 16);
    j.vtxPtrLo = w[4];
    j.vtxPtrHi = w[5];
    j.count = w[6];
    j.idxCount = w[7] & 0xFFFFu;
    j.cover = static_cast<uint8_t>(w[7] >> 16);
    j.prevIsDraw = static_cast<uint8_t>(w[7] >> 24);
}
// Whether job j can be in the run: everything but its own fields (SubOf) is the run's, and its vertices follow the last job's.
inline bool RunTakes(const DrawJob& j) {
    const DrawJob& b = g_run.base;
    const uint32_t* last = g_run.sub[g_run.n - 1];
    return j.kind == b.kind && j.gxPrim == b.gxPrim && j.prim == b.prim && j.copyable == b.copyable && j.layoutMask == b.layoutMask &&
           j.chunk == b.chunk && j.stride == b.stride && j.vsTwin == b.vsTwin && j.vbuf == b.vbuf && j.vtxOffset == b.vtxOffset &&
           j.idxOffset == b.idxOffset && j.vtxFirst == b.vtxFirst && j.padTwin == b.padTwin && j.pricePhase == b.pricePhase && j.owner == b.owner &&
           j.depthMark == b.depthMark && j.playerMark == b.playerMark &&
           j.ab == 0 && b.ab == 0 && !((j.cover | b.cover) & 8u) && // (GXV_CLEARQ: a clear quad carries its colour in the job: never in a run)
            // (GXV_SHADOWFILL_BOUNDS: a job with bounds of its own is never in a run: its bounds are not a run's)
           j.clearRgba == b.clearRgba && // (GXV_SHV_JOIN=2: a volume's place in the list of rectangles)
           j.vtxStart == last[1] + last[6] * j.stride && j.first == last[0] + last[6];
}
void FlushRun(); // (below: writes the run out; called by Begin for any other operation, and by Publish)
int g_sentFs = -1, g_sentVs = -1;
struct SentState {
    bool valid = false;
    uint16_t vsId = 0, useFs = 0;
    uint8_t texMask = 0;
    uint32_t serial = 0;
} g_sent;
// GXV_FECUT_KEYID (read once; default 0 = as before): a shader key is copied into the operations once per id, not at every change.
// The player sent the whole fragment key (412 bytes, 103 words) to the finishing thread whenever the draw's fragment shader changed
// (and the vertex key, 100 bytes, whenever the vertex shader did): a few hundred times a picture of the lit Comet Observatory, each
// time 13 cache lines read from the key and 13 written into the operation chunk, which the finishing thread on the other core then
// reads back (the lines move between the cores). With =1 the first send of an id carries the key and the id (OP_SETFSK / OP_SETVSK)
// and the finishing side keeps it by id (Finisher::fsById / vsById); every later send of that id is one word (OP_SETFSID / OP_SETVSID),
// and the finishing side copies its own kept key. Exact: a registry id names one key for the life of the process (vgx_draw.cpp Lookup
// only appends; the keys are never changed or freed), the player sends a draw's key with the key's own id (cur.fs / cur.vs with
// cur.fsId / cur.vsId, ResolveKeysCached copies the registry's key), and the operations run in order on one reader at a time (the
// finishing thread or the player in Drain), so the keeping send runs before any one-word send of the id. Ids at or above kKeyIdMax
// are sent whole as before. Memory: the finishing side keeps one key per id it was sent (412 or 100 bytes; at most kKeyIdMax of each) and
// a pointer per id below the highest one sent.
inline bool KeyIdOn() { return VGX_KNOB(EnvInt("GXV_FECUT_KEYID", 0) != 0) != 0; }
constexpr uint32_t kKeyIdMax = 4096;
uint8_t g_fsKept[kKeyIdMax], g_vsKept[kKeyIdMax]; // (the player's: ids whose key the finishing side keeps; set at the keeping send)
uint64_t g_keyIdSends[4] = {}; // (counters: fragment keys sent whole / by id, vertex keys sent whole / by id; the player's)
bool g_finished = false;
struct SpinSite { std::atomic<uint32_t> waits{0}, spunOut{0}, takeOvers{0}, maxUs{0}, maxEverUs{0}; };
SpinSite g_spin[2]; // (hitch30: see SpinCounters)
std::atomic<int64_t> g_waitNs{0};      // the player's waits for the finishing thread (all frames; read by the perf line)
std::atomic<uint32_t> g_waitFrames{0}; // frames finished split
uint64_t g_grows = 0;

// ---- finishing side
struct Finisher {
    State gb; // (only what the block builders read is kept up to date)
    FsKey fsInline;
    VsKey vsInline;
    const FsKey* fsPtr = &fsInline;
    const VsKey* vsPtr = &vsInline;
    uint16_t vsId = 0, useFs = 0;
    uint8_t texMask = 0;
    uint32_t serial = 0;
    RenderState rs;
    TexBind tex[8];
    UniArena uni;
    uint32_t blockOff[UB_COUNT] = {kNoBlock, kNoBlock, kNoBlock, kNoBlock, kNoBlock, kNoBlock};
    uint32_t blockLen[UB_COUNT] = {};
    std::vector<DrawRec> draws;
    std::vector<uint16_t, NoInitAlloc<uint16_t>> idx;
    int lastDraw = -1;
    uint32_t lastRecSerial = 0, records = 0;
    RigidRun rig;                  // GXV_RIGIDMERGE
    std::vector<uint32_t> results; // per job: the record it made, or ~0 (merged)
    std::vector<uint8_t> joinLog;  // GXV_RIGIDMERGE_DLLEARN: per job, whether it joined the previous record
    bool fsDst = false;            // GXV_REC_SIG: useFs's key writes the destination-alpha constant (false: no, or not known)
    std::vector<uint32_t> sigs;    // GXV_REC_SIG: a word per record (vgx_recsig.h)
    uint32_t rowMismatches = 0;    // (GXV_SPLIT=2) the matrix rows the player computed differ from the builder's
    std::vector<std::unique_ptr<FsKey>> fsById; // (GXV_FECUT_KEYID) the keys sent with OP_SETFSK / OP_SETVSK, by id (kept for the
    std::vector<std::unique_ptr<VsKey>> vsById; // process's life; one allocation per id sent, a pointer per id below the highest)
    FogLinCache fogLin;
    void ResetFrame() {
        uni.clear();
        draws.clear();
        idx.clear();
        results.clear();
        joinLog.clear();
        sigs.clear();
        for (int b = 0; b < UB_COUNT; ++b) { blockOff[b] = kNoBlock; blockLen[b] = 0; }
        lastDraw = -1;
        records = 0;
        rig = RigidRun{};
    }
};
#if !defined(VGX_CLONE_B)
// GXV_MTXDELTA (default 1; 0: every row the vertex shader reads goes in every OP_MTX, as before): the finishing thread keeps the rows it was given (F->gb), so
// a row the player sent before and has not changed since stays out of the operation. g_mtxSent is the player's copy of what the finisher holds; it is dropped
// whenever anything else could have written those rows (GXV_FE_TWOCORE's second worker, the Finisher made anew).
struct MtxSent {
    uint64_t pos = 0, post = 0;   // valid rows
    uint32_t nrm = 0;
    float xfPos[64][4], xfNrm[32][3], xfPost[64][4];
} g_mtxSent;
bool MtxDeltaOn() {
    static const bool on = VGX_KNOB(EnvInt("GXV_MTXDELTA", 1) != 0) != 0;
    return on;
}
#endif
Finisher* F = nullptr;

// ---- GXV_SPLIT=2: the single-thread code for the moved work, on the player, into shadow buffers
struct Shadow {
    UniArena uni;
    uint32_t blockOff[UB_COUNT] = {kNoBlock, kNoBlock, kNoBlock, kNoBlock, kNoBlock, kNoBlock};
    uint32_t blockLen[UB_COUNT] = {};
    std::vector<DrawRec> draws;
    std::vector<uint16_t, NoInitAlloc<uint16_t>> idx;
    std::vector<Cmd> cmds;
    int lastDraw = -1;
    uint32_t lastRecSerial = 0, records = 0;
    RigidRun rig;
    std::vector<VtxWrite> vtxLog; // the palette indices the single-thread code would have written into vertices (GXV_RIGIDMERGE)
    std::vector<uint32_t> results;
    std::vector<uint8_t> joinLog; // GXV_RIGIDMERGE_DLLEARN
    size_t scan = 0; // commands of the frame's list copied into `cmds` so far
    struct Xf { size_t off; uint32_t bytes; size_t at; uint32_t stride; };
    std::vector<Xf> xf;          // transformed vertex ranges, and where the expected bytes are in xfData
    std::vector<uint8_t> xfData;
    uint32_t rowMismatches = 0;
    FogLinCache fogLin;
    // totals
    uint64_t frames = 0, badFrames = 0, jobs = 0, badRecords = 0, badCmds = 0, badIdx = 0, badUni = 0, badXf = 0, badRows = 0, badResults = 0;
    void ResetFrame() {
        uni.clear();
        draws.clear();
        idx.clear();
        cmds.clear();
        results.clear();
        joinLog.clear();
        xf.clear();
        xfData.clear();
        for (int b = 0; b < UB_COUNT; ++b) { blockOff[b] = kNoBlock; blockLen[b] = 0; }
        lastDraw = -1;
        records = 0;
        rig = RigidRun{};
        vtxLog.clear();
        scan = 0;
        rowMismatches = 0;
    }
};
Shadow* V = nullptr;
inline bool Verify() { return g_mode == 2; }
BlockCtx ShadowBlocks(bool stale) { return BlockCtx{&V->uni, V->blockOff, V->blockLen, stale, true, CurrentFrame(), &V->fogLin}; }

// ---- writing operations (player)
inline uint32_t* Begin(uint32_t type, uint32_t words) {
    if (__builtin_expect(g_run.n != 0, 0) && type != OP_XFORM) FlushRun(); // (GXV_FXJOIN: the run before anything but a transform)
    if (g_wrPos + 2 + words > g_chunkWords) { // (room for an OP_NEXT is always kept)
        Chunk* nx = TakeChunk();
        g_wr->next = nx;
        g_wr->w[g_wrPos] = OP_NEXT;
        ++g_produced;
        g_wr = nx;
        g_wrPos = 0;
    }
    g_wr->w[g_wrPos] = type | (words << 8);
    return &g_wr->w[g_wrPos + 1];
}
inline void End(uint32_t words) {
    g_wrPos += 1 + words;
    ++g_produced;
}
inline void Publish() {
    if (g_run.n) FlushRun(); // (GXV_FXJOIN: what is held goes out first)
#if defined(VGX_CLONE_B)
    return; // (GXV_FE_TWOCORE: the second worker's operations go to the player, vgx2_b_split_end)
#endif
    g_published.store(g_produced, std::memory_order_release);
}
// (GXV_SPLIT_WAKESTAT=1, with GXV_WORKLOAD_PROBE=1: what the wake-ups cost the player. Wake calls are one per GXV_SPLIT_WAKE_JOBS jobs; a call that
// finds the finishing thread asleep takes the mutex and signals the condition variable, three kernel calls on the console. g_wakeNs is the time of
// those, read with the clock only when the statistics are asked for; g_finSleeps counts the times the finishing thread went to sleep.)
uint64_t g_wakeCalls = 0, g_wakeNotifies = 0, g_wakeNs = 0, g_finSleeps = 0;
bool WakeStat() {
    const bool on = VGX_KNOB(EnvInt("GXV_SPLIT_WAKESTAT", 0) != 0) != 0;
    return on;
}
// GXV_SPLIT_WAKE_JOBS=<n> (read once; 4..256, default 16 = as before): jobs between two wake-ups of the finishing thread. A larger n means fewer
// kernel calls on the player while the finishing thread sleeps between batches; the operations and their order are the same, the finishing thread
// is a little further behind and the player runs a little more of the tail itself at the frame's end (Drain).
uint32_t WakeJobs() {
    const uint32_t n = static_cast<uint32_t>(VGX_KNOB([] {
        const long v = EnvInt("GXV_SPLIT_WAKE_JOBS", 16);
        return static_cast<uint32_t>(v < 4 ? 16 : v > 256 ? 256 : v);
    }()));
    return n;
}
void Wake(bool always) {
#if defined(VGX_CLONE_B)
    (void)always;
    return;
#endif
    Publish(); // (GXV_SPLIT_PUBLISH: what is there, before the finishing thread is woken for it)
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ++g_wakeCalls;
    // Dekker pair with ThreadMain's seq_cst store(g_bSleeping=true) + seq_cst load(g_published):
    // fence above orders our Publish() store before this relaxed load (avoids 2 redundant dmb ish per Wake on ARMv7).
    if (always || g_bSleeping.load(std::memory_order_relaxed)) {
        ++g_wakeNotifies;
        const int64_t t0 = WakeStat() ? NowNs() : 0;
        SignalFinisher();
        if (t0) g_wakeNs += static_cast<uint64_t>(NowNs() - t0);
    }
}
// After `n` jobs. GXV_SPLIT_POLL_US=<n> (ported from Producdevity's fork; read once; 0..2000, default 0 = off): the first job of a
// frame wakes the finishing thread once; until FinishFrame it then looks for work every n microseconds itself instead of being
// woken every 16 jobs. A wake-up of a sleeping thread is a mutex and a condition-variable signal, a kernel call on the player
// (the fork measured ~5 % of the player's time on the console at one per 16 draws; ours sleeps after 64 empty loads, as theirs did).
// The operations, their order and who runs them are unchanged; publication stays every GXV_SPLIT_PUBLISH jobs.
void WakeCounted(uint32_t n) {
#if defined(VGX_CLONE_B)
    (void)n;
    return;
#endif
    if (g_pollUs > 0) {
        if (!g_framing.load(std::memory_order_relaxed)) {
            g_framing.store(true, std::memory_order_relaxed);
            Wake(false);
        }
        return;
    }
    g_jobsSinceWake += n;
    if (g_jobsSinceWake >= (g_phaseWakes ? g_wakePlan.threshold(g_jobs) : WakeJobs())) {
        g_jobsSinceWake = 0;
        Wake(false);
    }
}
// Returns when everything written so far has been done: by the finishing thread, or by the player itself when that thread
// is not running (the player takes the reader over as soon as the finishing thread lets go of it).
void Drain() {
    Publish();
    const uint32_t target = g_produced;
    if (g_done.load(std::memory_order_acquire) == target) return;
    const int64_t t0 = NowNs();
    int64_t lastReport = t0;
    for (unsigned spins = 0;; ++spins) {
        if (g_done.load(std::memory_order_acquire) == target) break;
        // TTAS: read-only probe first so spinning never bounces exclusive cache-line ownership away from the finisher core.
        if (!g_busy.load(std::memory_order_relaxed) && !g_busy.exchange(true, std::memory_order_acquire)) {
            g_stolen.fetch_add(RunUpTo(target, ~0u), std::memory_order_relaxed);
            g_busy.store(false, std::memory_order_seq_cst);
            if (g_bBusyWait.load(std::memory_order_seq_cst)) {
                SignalFinisher();
            }
            break;
        }
        // (the finishing thread is in the middle of a batch: a few dozen operations)
        if (spins < 512) {
#if defined(__arm__) || defined(__aarch64__)
            __asm__ __volatile__("yield");
#endif
            continue;
        }
        g_aWaiting.store(true, std::memory_order_seq_cst);
        if (g_busy.load(std::memory_order_seq_cst)) {
#ifdef __vita__
            if (g_semA >= 0) {
                SceUInt to = 1000;
                sceKernelWaitSema(g_semA, 1, &to);
            } else
#endif
            {
                std::unique_lock<std::mutex> lk(g_mtx);
                g_cvA.wait_for(lk, std::chrono::milliseconds(1), [] { return !g_busy.load(std::memory_order_acquire); });
            }
        }
        g_aWaiting.store(false, std::memory_order_relaxed);
        const int64_t now = NowNs();
        if (now - lastReport > 2000000000ll) {
            lastReport = now;
            Log("fesplit: the player has waited %.0f ms for the finishing thread to let go of the reader (%u of %u operations done)", (now - t0) / 1e6,
                g_done.load(), target);
        }
    }
    g_waitNs.fetch_add(NowNs() - t0, std::memory_order_relaxed);
}

void SendFs(uint16_t fsId, const FsKey& fs) {
    if (g_sentFs == fsId) return;
    g_sentFs = fsId;
    constexpr uint32_t n = sizeof(FsKey) / 4;
    if (KeyIdOn() && fsId < kKeyIdMax) { // (GXV_FECUT_KEYID: see g_fsKept)
        if (g_fsKept[fsId]) {
            Begin(OP_SETFSID, 1)[0] = fsId;
            End(1);
            ++g_keyIdSends[1];
            return;
        }
        g_fsKept[fsId] = 1;
        uint32_t* p = Begin(OP_SETFSK, n + 1);
        p[0] = fsId;
        CopyWords(p + 1, &fs, n);
        End(n + 1);
        ++g_keyIdSends[0];
        return;
    }
    CopyWords(Begin(OP_SETFS, n), &fs, n);
    End(n);
}
void SendVs(uint16_t vsId, const VsKey& vs) {
    if (g_sentVs == vsId) return;
    g_sentVs = vsId;
    constexpr uint32_t n = sizeof(VsKey) / 4;
    if (KeyIdOn() && vsId < kKeyIdMax) { // (GXV_FECUT_KEYID)
        if (g_vsKept[vsId]) {
            Begin(OP_SETVSID, 1)[0] = vsId;
            End(1);
            ++g_keyIdSends[3];
            return;
        }
        g_vsKept[vsId] = 1;
        uint32_t* p = Begin(OP_SETVSK, n + 1);
        p[0] = vsId;
        CopyWords(p + 1, &vs, n);
        End(n + 1);
        ++g_keyIdSends[2];
        return;
    }
    CopyWords(Begin(OP_SETVS, n), &vs, n);
    End(n);
}
// (GXV_REC_SIG) whether the key of shader id `fs` writes the destination-alpha constant: 0 not asked yet, 1 no, 2 yes (a registry id names one key for good).
bool SigDstAlpha(uint16_t fs) {
#if defined(VGX_CLONE_B)
    (void)fs;
    return false; // (GXV_FE_TWOCORE's second worker has no registry: not known, the word claims more)
#else
    static uint8_t known[kKeyIdMax];
    if (fs >= kKeyIdMax || RecSigMode() == 0) return false;
    if (!known[fs]) known[fs] = FsIdDstAlpha(fs) ? 2 : 1;
    return known[fs] == 2;
#endif
}
void SendState(const DrawStateRef& st) {
    if (g_sent.valid && g_sent.serial == st.serial && g_sent.vsId == st.vsId && g_sent.useFs == st.useFs && g_sent.texMask == st.texMask) return;
    g_sent.valid = true;
    g_sent.serial = st.serial;
    g_sent.vsId = st.vsId;
    g_sent.useFs = st.useFs;
    g_sent.texMask = st.texMask;
    constexpr uint32_t n = 3 + 11 + kTexWords;
    uint32_t* p = Begin(OP_STATE, n);
    p[0] = st.vsId | (static_cast<uint32_t>(st.useFs) << 16);
    p[1] = st.texMask | (SigDstAlpha(st.useFs) ? 0x100u : 0u);
    p[2] = st.serial;
    CopyWords(p + 3, st.rs, 11);
    CopyWords(p + 14, st.tex, kTexWords);
    End(n);
}

// (a repeat names an earlier job: by now every draw that joined that job's record is in it; a job that joined another's record has nothing of its own)
template <class Results>
inline uint32_t FinishAny(FinishCtx& c, const DrawJob& j, const DrawStateRef& st, const Results& results) {
    if (__builtin_expect(j.kind == JOB_REPEAT, 0)) {
        const uint32_t src = j.first < results.size() ? results[j.first] : ~0u;
        if (c.joinLog) c.joinLog->push_back(0);
        return src == ~0u ? ~0u : FinishRepeat(c, src, st);
    }
    return j.kind == JOB_STATIC ? FinishStatic(c, j, st) : FinishDraw(c, j, st);
}
// ---- the finishing thread
inline BlockCtx FinBlocks(bool stale) { return BlockCtx{&F->uni, F->blockOff, F->blockLen, stale, false, 0, &F->fogLin}; }
// (GXV_REC_SIG) the words of the records made since the last call. A job makes one record or joins the last one, which keeps its textures, render state and TEV block
// (the merge asks for the same words) and can only lose its cover marks, so a word is final when its record is made.
inline void NoteSigs() {
    if (F->sigs.size() == F->draws.size() || RecSigMode() == 0) return;
    for (size_t i = F->sigs.size(); i < F->draws.size(); ++i) {
        const DrawRec& d = F->draws[i];
        const size_t tev = d.ublock[UB_TEV];
        const bool zero = d.ublock[UB_TEV] != kNoBlock && tev + TEV_MISC + 3 <= F->uni.size() && F->uni[tev + TEV_MISC + 2] == 0.0f;
        F->sigs.push_back(recsig::Of(d, F->fsDst && d.fsId == F->useFs, zero));
    }
}
void Run(uint32_t type, const uint32_t* p) {
    State& s = F->gb;
    switch (type) {
    case OP_SETFS: CopyWords(&F->fsInline, p, sizeof(FsKey) / 4); F->fsPtr = &F->fsInline; break;
    case OP_SETVS: CopyWords(&F->vsInline, p, sizeof(VsKey) / 4); F->vsPtr = &F->vsInline; break;
    case OP_SETFSK: // (GXV_FECUT_KEYID: the key, kept by its id)
        if (F->fsById.size() <= p[0]) F->fsById.resize(p[0] + 1u);
        if (!F->fsById[p[0]]) F->fsById[p[0]] = std::make_unique<FsKey>();
        CopyWords(F->fsById[p[0]].get(), p + 1, sizeof(FsKey) / 4);
        F->fsPtr = F->fsById[p[0]].get();
        break;
    case OP_SETVSK:
        if (F->vsById.size() <= p[0]) F->vsById.resize(p[0] + 1u);
        if (!F->vsById[p[0]]) F->vsById[p[0]] = std::make_unique<VsKey>();
        CopyWords(F->vsById[p[0]].get(), p + 1, sizeof(VsKey) / 4);
        F->vsPtr = F->vsById[p[0]].get();
        break;
    case OP_SETFSID: F->fsPtr = F->fsById[p[0]].get(); break; // (kept by an earlier OP_SETFSK of the id)
    case OP_SETVSID: F->vsPtr = F->vsById[p[0]].get(); break;
    case OP_PROJ: {
        CopyWords(&s.xfReg[0x20], p + 1, 7);
        BlockCtx c = FinBlocks(p[0] != 0);
        BuildProjC(c, s);
        break;
    }
    case OP_MTX: {
        const bool soft = (p[0] & 1) != 0, stale = (p[0] & 2) != 0;
        s.matIdxA = p[1];
        s.matIdxB = p[2];
        CopyWords(&s.xfReg[0x50], p + 3, 8);
        uint64_t pos = p[11] | (static_cast<uint64_t>(p[12]) << 32);
        uint32_t nrm = p[13];
        uint64_t post = p[14] | (static_cast<uint64_t>(p[15]) << 32);
        const uint64_t used = p[16] | (static_cast<uint64_t>(p[17]) << 32);
        const uint32_t* q = p + 18;
        for (; pos; pos &= pos - 1, q += 4) CopyWords(s.xfPos[__builtin_ctzll(pos)], q, 4);
        for (; nrm; nrm &= nrm - 1, q += 3) CopyWords(s.xfNrm[__builtin_ctz(nrm)], q, 3);
        for (; post; post &= post - 1, q += 4) CopyWords(s.xfPost[__builtin_ctzll(post)], q, 4);
        BlockCtx c = FinBlocks(stale);
        const uint64_t rows = BuildMtxC(c, s, *F->vsPtr, soft);
        if (rows != used) ++F->rowMismatches;
        break;
    }
    case OP_LIGHT: {
        CopyWords(&s.xfReg[0x0A], p + 1, 4);
        const uint32_t n = p[5];
        for (uint32_t i = 0; i < n; ++i) CopyWords(s.xfLight[i], p + 6 + i * 16, 16);
        BlockCtx c = FinBlocks(p[0] != 0);
        BuildLightC(c, s, *F->vsPtr);
        break;
    }
    case OP_TEV: {
        const bool fold = (p[0] & 1) != 0, stale = (p[0] & 2) != 0;
        uint16_t texW[8], texH[8];
        for (int m = 0; m < 8; ++m) {
            texW[m] = static_cast<uint16_t>(p[1 + m]);
            texH[m] = static_cast<uint16_t>(p[1 + m] >> 16);
        }
        CopyWords(s.tevReg, p + 9, 16);
        CopyWords(s.tevKonst, p + 25, 16);
        CopyWords(&s.bp[0x06], p + 41, 9);
        s.bp[0x25] = p[50];
        s.bp[0x26] = p[51];
        s.bp[0x42] = p[52];
        CopyWords(&s.bp[0xEE], p + 53, 7);
        s.xfReg[0x1C] = p[60];
        s.xfReg[0x1F] = p[61];
        if (FixLodBias()) // (GXV_FIX_LODBIAS: the texture units' mode0 and mode1)
            for (unsigned m = 0; m < 8; ++m) {
                s.bp[fixes::TexMode0Reg(m)] = p[62 + m];
                s.bp[fixes::TexMode1Reg(m)] = p[70 + m];
            }
        if (p[0] & 4u) CopyWords(&s.bp[0x30], p + (FixLodBias() ? 78 : 62), 16); // (GXV_FIX_SUSCALE: the coordinates' texel sizes)
        BlockCtx c = FinBlocks(stale);
        BuildTevC(c, s, *F->fsPtr, texW, texH, fold);
        break;
    }
    case OP_STATE:
        F->vsId = static_cast<uint16_t>(p[0]);
        F->useFs = static_cast<uint16_t>(p[0] >> 16);
        F->texMask = static_cast<uint8_t>(p[1]);
        F->fsDst = (p[1] & 0x100u) != 0;
        F->serial = p[2];
        CopyWords(&F->rs, p + 3, 11);
        CopyWords(F->tex, p + 14, kTexWords);
        break;
    case OP_JOB: {
        DrawJob j;
        CopyWords(&j, p, kJobWords);
        FinishCtx c{&F->draws, &F->idx, nullptr, F->blockOff, &F->lastDraw, &F->lastRecSerial, &F->records, false, &F->uni, &F->rig, nullptr,
                    RigidMergeLearnMax() ? &F->joinLog : nullptr};
        const DrawStateRef st{F->vsId, F->useFs, F->texMask, F->serial, &F->rs, F->tex};
        F->results.push_back(FinishAny(c, j, st, F->results));
        NoteSigs();
        break;
    }
    case OP_JOBS: {
        // (GXV_FXJOIN: p[0] jobs, the run's job, then per job its own fields; each one exactly as an OP_JOB of it)
        const uint32_t n = p[0];
        DrawJob j;
        CopyWords(&j, p + 1, kJobWords);
        FinishCtx c{&F->draws, &F->idx, nullptr, F->blockOff, &F->lastDraw, &F->lastRecSerial, &F->records, false, &F->uni, &F->rig, nullptr,
                    RigidMergeLearnMax() ? &F->joinLog : nullptr};
        const DrawStateRef st{F->vsId, F->useFs, F->texMask, F->serial, &F->rs, F->tex};
        const uint32_t* w = p + 1 + kJobWords;
        for (uint32_t k = 0; k < n; ++k, w += kSubWords) {
            ApplySub(j, w);
            F->results.push_back(FinishDraw(c, j, st));
        }
        NoteSigs();
        break;
    }
    case OP_XFORM: {
        uint64_t a = p[0] | (static_cast<uint64_t>(p[1]) << 32);
        uint8_t* v = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(a));
        SoftTransformWith(v, p[2], MakeLayout(p[3]), reinterpret_cast<const float*>(p + 4), reinterpret_cast<const float*>(p + 16));
        break;
    }
    case OP_COPY: { // (GXV_SPLIT_COPY)
        const uint64_t d = p[0] | (static_cast<uint64_t>(p[1]) << 32), from = p[2] | (static_cast<uint64_t>(p[3]) << 32);
        std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(d)), reinterpret_cast<const void*>(static_cast<uintptr_t>(from)), p[4]);
        break;
    }
    case OP_CALL: { // (GXV_FE_PARALLEL)
        const uint64_t f = p[0] | (static_cast<uint64_t>(p[1]) << 32);
        reinterpret_cast<CallFn>(static_cast<uintptr_t>(f))(p + 2);
        break;
    }
    default:
        Log("fesplit: unknown operation %u", type);
        break;
    }
}

uint32_t RunUpTo(uint32_t target, uint32_t max) {
    // (`target` was published when it was read; the reader may be past it if the other thread ran in between)
    uint32_t left = target - g_rd.done;
    if (left > 0x80000000u) left = 0;
    if (left > max) left = max;
    uint32_t n = 0;
    for (; n < left; ++n) {
        const uint32_t h = g_rd.ch->w[g_rd.pos];
        const uint32_t type = h & 0xFFu;
        if (type == OP_NEXT) {
            Chunk* nx = g_rd.ch->next;
            GiveChunk(g_rd.ch);
            g_rd.ch = nx;
            g_rd.pos = 0;
        } else {
            Run(type, &g_rd.ch->w[g_rd.pos + 1]);
            g_rd.pos += 1 + (h >> 8);
        }
        ++g_rd.done;
    }
    g_done.store(g_rd.done, std::memory_order_release);
    return n;
}

// GXV_SPLIT_JITTER=1 (diagnostic, for tests of the hand-over): the finishing thread sleeps a random 0-200 us at its decision
// points, so that the player overtakes it at every possible moment.
void Jitter() {
    static const bool on = diag::Int("GXV_SPLIT_JITTER", 0) != 0;
    if (!on) return;
    static uint32_t r = 12345;
    r = r * 1103515245u + 12345u;
    if ((r >> 16) & 1) std::this_thread::sleep_for(std::chrono::microseconds((r >> 8) % 200));
}

void ThreadMain() {
    if (g_threadInit) g_threadInit(g_core);
    int64_t lastCpu = 0, lastTick = 0;
    bool awake = false;
    for (;;) {
        uint32_t pub = g_published.load(std::memory_order_acquire);
        uint32_t done = g_done.load(std::memory_order_acquire);
        if (pub == done) {
            for (int i = 0; i < 64 && pub == done; ++i) pub = g_published.load(std::memory_order_relaxed);
            if (pub != done) {
                std::atomic_thread_fence(std::memory_order_acquire);
            } else {
                if (awake) { awake = false; if (port_core3_finisher) port_core3_finisher(2); }
                if (port_thread_cpu_us) {
                    const int64_t now = NowNs();
                    if (now - lastCpu > 50000000) { // (every 50 ms at most: it is a system call)
                        lastCpu = now;
                        g_bCpuUs.store(port_thread_cpu_us(), std::memory_order_relaxed);
                    }
                }
                if (g_threadTick) {
                    const int64_t now = NowNs();
                    if (now - lastTick > 500000000) { // (every 500 ms at most)
                        lastTick = now;
                        g_threadTick();
                    }
                }
                if (g_pollUs > 0 && g_framing.load(std::memory_order_relaxed)) {
                    // (GXV_SPLIT_POLL_US: the player does not wake this thread during a frame; a sleep here is this thread's
                    // kernel call, not the player's)
                    std::this_thread::sleep_for(std::chrono::microseconds(g_pollUs));
                    continue;
                }
                ++g_finSleeps;
                g_bSleeping.store(true, std::memory_order_seq_cst);
                if (g_published.load(std::memory_order_seq_cst) == done) {
#ifdef __vita__
                    if (g_semB >= 0) {
                        SceUInt to = 2000;
                        sceKernelWaitSema(g_semB, 1, &to);
                    } else
#endif
                    {
                        std::unique_lock<std::mutex> lk(g_mtx);
                        g_cvB.wait_for(lk, std::chrono::milliseconds(2), [done] { return g_published.load(std::memory_order_acquire) != done; });
                    }
                }
                g_bSleeping.store(false, std::memory_order_relaxed);
                continue;
            }
        }
        if (!awake) { awake = true; if (port_core3_finisher) port_core3_finisher(0); }
        Jitter();
        if (g_busy.exchange(true, std::memory_order_acquire)) {
            // (the player is doing the rest itself: it is quick)
            g_bBusyWait.store(true, std::memory_order_seq_cst);
            if (g_busy.load(std::memory_order_seq_cst)) {
#ifdef __vita__
                if (g_semB >= 0) {
                    SceUInt to = 1000;
                    sceKernelWaitSema(g_semB, 1, &to);
                } else
#endif
                {
                    std::unique_lock<std::mutex> lk(g_mtx);
                    g_cvB.wait_for(lk, std::chrono::milliseconds(1), [] { return !g_busy.load(std::memory_order_acquire); });
                }
            }
            g_bBusyWait.store(false, std::memory_order_relaxed);
            continue;
        }
        // (in batches, so that the player can take over at the end of its frame without waiting long; what is published is read
        // again now that the reader is ours: the player may have run some of it meanwhile)
        RunUpTo(g_published.load(std::memory_order_acquire), 96);
        Jitter();
        g_busy.store(false, std::memory_order_seq_cst);
        if (g_aWaiting.load(std::memory_order_seq_cst)) {
            SignalPlayer();
        }
        if (port_core3_finisher) port_core3_finisher(1);  // (after the player was told: a nap here never holds it up)
    }
}

bool DiagnosticsInTheWay() {
    static const bool fixed = diag::Int("GXV_TRACE", -1) >= 0 || diag::Int("GXV_TRACE_DRAWS", 0) > 0 || diag::Int("GXV_MERGEFAST", 1) == 2 ||
                              diag::Int("GXV_SOFTNEON", 1) == 2 || diag::Int("GXV_RESOLVEFAST", 1) == 2;
    return fixed || stats::Detailed();
}

void Start() {
#if defined(VGX_CLONE_B)
    return; // (GXV_FE_TWOCORE: never a thread of its own)
#endif
    F = new Finisher();
#if !defined(VGX_CLONE_B)
    g_mtxSent.pos = 0; g_mtxSent.post = 0; g_mtxSent.nrm = 0;
    g_mtxPosUnsent = ~0ull; g_mtxNrmUnsent = ~0u; g_mtxPostUnsent = ~0ull;
#endif
    arena::ReserveSplit(F->draws, F->idx, F->uni, arena::Get()); // (they are swapped into the frame buffers: vgx_arena.h)
    if (Verify()) V = new Shadow();
    g_chunkWords = static_cast<uint32_t>(std::clamp<long>(EnvInt("GXV_SPLIT_CHUNK", 64), 4, 64)) << 8; // (the second worker of GXV_FE_TWOCORE fills its chunks as before)
    g_firstChunk = g_wr = TakeChunk();
    g_wrPos = 0;
    g_rd.ch = g_firstChunk;
#ifdef __vita__
    if (g_semA < 0) g_semA = sceKernelCreateSema("vgx_fe_a", 0, 0, 1, nullptr);
    if (g_semB < 0) g_semB = sceKernelCreateSema("vgx_fe_b", 0, 0, 1, nullptr);
#endif
    // (256 KiB of stack: the block builders keep a few KiB of floats on it; the system default is smaller on some hosts)
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256u << 10);
    pthread_t th;
    if (pthread_create(&th, &attr, [](void*) -> void* { ThreadMain(); return nullptr; }, nullptr) != 0) {
        pthread_attr_destroy(&attr);
#ifdef __vita__
        if (g_semA >= 0) { sceKernelDeleteSema(g_semA); g_semA = -1; }
        if (g_semB >= 0) { sceKernelDeleteSema(g_semB); g_semB = -1; }
#endif
        Log("fesplit: the finishing thread could not be started: the split stays off");
        g_mode = 0;
        return;
    }
    pthread_attr_destroy(&attr);
    pthread_detach(th);
    g_started = true;
    Log("fesplit: front-end split on (GXV_SPLIT=%d): uniform blocks, draw records and CPU transforms are finished on a thread of their own "
        "(core %d)%s", g_mode, g_core, Verify() ? "; every frame is also finished the single-thread way and compared" : "");
}

bool SameRec(const DrawRec& a, const DrawRec& b) {
    return a.vsId == b.vsId && a.fsId == b.fsId && a.prim == b.prim && a.texMask == b.texMask && a.cover == b.cover && a.exX == b.exX &&
           a.exY == b.exY && a.exW == b.exW && a.exH == b.exH && a.layoutMask == b.layoutMask && a.vbuf == b.vbuf && a.vtxOffset == b.vtxOffset &&
           a.vtxCount == b.vtxCount && a.idxOffset == b.idxOffset && a.idxCount == b.idxCount && a.vtxFirst == b.vtxFirst && a.vchunk == b.vchunk &&
           SameWords(a.ublock, b.ublock, UB_COUNT) && SameStruct(a.rs, b.rs) && SameWords(a.tex, b.tex, kTexWords) && a.ab == b.ab &&
           (!a.ab || (a.abX == b.abX && a.abY == b.abY && a.abW == b.abW && a.abH == b.abH));
}

// GXV_SPLIT=2: the frame's commands since the last call go into the shadow list as the single-thread path had them.
void ShadowSync(const std::vector<Cmd>& cmds) {
    for (size_t i = V->scan; i < cmds.size(); ++i) {
        const Cmd c = cmds[i];
        if (c.type == CMD_DRAW) continue; // (a placeholder: the shadow has its own records)
        V->cmds.push_back(c);
        // (what QueueCopyTex, QueueCopyDisp, QueueSetTarget do to the merge candidate)
        if (c.type == CMD_COPY_TEX || c.type == CMD_COPY_DISP || c.type == CMD_SET_TARGET) V->lastDraw = -1;
    }
    V->scan = cmds.size();
}

void Compare(CmdBuf& buf) {
    Shadow& v = *V;
    ++v.frames;
    v.jobs += F->results.size();
    unsigned bad = 0;
    char what[256] = "";
    if (F->results.size() != v.results.size()) {
        ++v.badResults;
        if (bad++ == 0) std::snprintf(what, sizeof what, "%" VGX_PRIZU " jobs finished, %" VGX_PRIZU " in the shadow", F->results.size(), v.results.size());
    } else {
        for (size_t i = 0; i < v.results.size(); ++i)
            if (F->results[i] != v.results[i]) {
                ++v.badResults;
                if (bad++ == 0) std::snprintf(what, sizeof what, "job %" VGX_PRIZU ": record %d, shadow %d", i, (int)F->results[i], (int)v.results[i]);
                break;
            }
    }
    if (F->joinLog != v.joinLog) {
        ++v.badResults;
        if (bad++ == 0) std::snprintf(what, sizeof what, "join logs differ (%" VGX_PRIZU " / %" VGX_PRIZU " jobs)", F->joinLog.size(), v.joinLog.size());
    }
    if (buf.cmds.size() != v.cmds.size() || !std::equal(buf.cmds.begin(), buf.cmds.end(), v.cmds.begin(), [](const Cmd& a, const Cmd& b) { return a.type == b.type && a.arg == b.arg; })) {
        ++v.badCmds;
        if (bad++ == 0) std::snprintf(what, sizeof what, "command lists differ (%" VGX_PRIZU " / %" VGX_PRIZU " commands)", buf.cmds.size(), v.cmds.size());
    }
    if (F->draws.size() != v.draws.size()) {
        ++v.badRecords;
        if (bad++ == 0) std::snprintf(what, sizeof what, "%" VGX_PRIZU " records, shadow %" VGX_PRIZU "", F->draws.size(), v.draws.size());
    } else {
        for (size_t i = 0; i < v.draws.size(); ++i)
            if (!SameRec(F->draws[i], v.draws[i])) {
                ++v.badRecords;
                if (bad++ == 0)
                    std::snprintf(what, sizeof what, "record %" VGX_PRIZU " differs (vs %u/%u fs %u/%u vtx %u/%u idx %u/%u ub0 %u/%u)", i, F->draws[i].vsId, v.draws[i].vsId,
                                  F->draws[i].fsId, v.draws[i].fsId, F->draws[i].vtxCount, v.draws[i].vtxCount, F->draws[i].idxCount, v.draws[i].idxCount,
                                  F->draws[i].ublock[0], v.draws[i].ublock[0]);
                break;
            }
    }
    if (F->idx.size() != v.idx.size() || (!v.idx.empty() && std::memcmp(F->idx.data(), v.idx.data(), v.idx.size() * 2) != 0)) {
        ++v.badIdx;
        if (bad++ == 0) std::snprintf(what, sizeof what, "index arenas differ (%" VGX_PRIZU " / %" VGX_PRIZU ")", F->idx.size(), v.idx.size());
    }
    if (F->uni.size() != v.uni.size() || (!v.uni.empty() && !SameWords(F->uni.data(), v.uni.data(), static_cast<uint32_t>(v.uni.size())))) {
        ++v.badUni;
        size_t at = 0;
        while (at < F->uni.size() && at < v.uni.size() && std::memcmp(&F->uni[at], &v.uni[at], 4) == 0) ++at;
        if (bad++ == 0) std::snprintf(what, sizeof what, "uniform arenas differ (%" VGX_PRIZU " / %" VGX_PRIZU " floats, first at %" VGX_PRIZU ")", F->uni.size(), v.uni.size(), at);
    }
    for (const Shadow::Xf& x : v.xf) {
        // (the w of a position is where GXV_RIGIDMERGE writes a palette slot, after the transform: those are compared with the vtxLog's)
        bool same = x.off + x.bytes <= buf.vtx.size();
        for (uint32_t o = 0; same && o < x.bytes; o += x.stride)
            same = std::memcmp(buf.vtx.data() + x.off + o, v.xfData.data() + x.at + o, 12) == 0 &&
                   std::memcmp(buf.vtx.data() + x.off + o + 16, v.xfData.data() + x.at + o + 16, x.stride - 16) == 0;
        if (!same) {
            ++v.badXf;
            if (bad++ == 0) std::snprintf(what, sizeof what, "transformed vertices at %" VGX_PRIZU " (%u bytes) differ", x.off, x.bytes);
            break;
        }
    }
    for (const VtxWrite& w : v.vtxLog) {
        bool ok = w.off + static_cast<size_t>(w.count) * w.stride <= buf.vtx.size();
        for (uint32_t k = 0; ok && k < w.count; ++k) ok = std::memcmp(buf.vtx.data() + w.off + static_cast<size_t>(k) * w.stride + 12, &w.w, 4) == 0;
        if (!ok) {
            ++v.badXf;
            if (bad++ == 0) std::snprintf(what, sizeof what, "palette index of %u vertices at %" VGX_PRIZU " differs from %g", w.count, w.off, w.w);
            break;
        }
    }
    if (F->rowMismatches || v.rowMismatches) {
        ++v.badRows;
        if (bad++ == 0) std::snprintf(what, sizeof what, "matrix rows: %u (finishing) / %u (shadow) blocks used other rows than sent", F->rowMismatches, v.rowMismatches);
    }
    F->rowMismatches = 0;
    if (bad) {
        ++v.badFrames;
        if (v.badFrames <= 40) Log("fesplit: MISMATCH frame %llu: %s (%u differences)", static_cast<unsigned long long>(CurrentFrame()), what, bad);
    }
    if (v.frames == 1 || v.frames % 600 == 0)
        Log("fesplit: verify: %llu frames, %llu draws compared; %llu frames with mismatches (job results %llu, commands %llu, records %llu, indices %llu, "
            "uniforms %llu, transforms %llu, matrix rows %llu)",
            static_cast<unsigned long long>(v.frames), static_cast<unsigned long long>(v.jobs), static_cast<unsigned long long>(v.badFrames),
            static_cast<unsigned long long>(v.badResults), static_cast<unsigned long long>(v.badCmds), static_cast<unsigned long long>(v.badRecords),
            static_cast<unsigned long long>(v.badIdx), static_cast<unsigned long long>(v.badUni), static_cast<unsigned long long>(v.badXf),
            static_cast<unsigned long long>(v.badRows));
}

} // namespace

void SetThreadInit(void (*fn)(int core)) { g_threadInit = fn; }
void SetThreadTick(void (*fn)()) { g_threadTick = fn; }

uint32_t StolenOps() { return g_stolen.load(std::memory_order_relaxed); }
uint32_t BoundSpinUs() {
    static const uint32_t v = static_cast<uint32_t>(std::min<long>(std::max<long>(EnvInt("GXV_BOUND_SPIN_US", 100), 0), 2000));
    return v;
}
void NoteSpin(int site, int64_t waitNs, bool spunOut, bool tookOver) {
    SpinSite& c = g_spin[site];
    const uint32_t us = static_cast<uint32_t>(waitNs / 1000);
    c.waits.fetch_add(1, std::memory_order_relaxed);
    if (spunOut) c.spunOut.fetch_add(1, std::memory_order_relaxed);
    if (tookOver) c.takeOvers.fetch_add(1, std::memory_order_relaxed);
    uint32_t m = c.maxUs.load(std::memory_order_relaxed);
    while (us > m && !c.maxUs.compare_exchange_weak(m, us, std::memory_order_relaxed)) {}
    uint32_t e = c.maxEverUs.load(std::memory_order_relaxed);
    while (us > e && !c.maxEverUs.compare_exchange_weak(e, us, std::memory_order_relaxed)) {}
}
void SpinCounters(int site, uint32_t out[5]) {
    SpinSite& c = g_spin[site];
    out[0] = c.waits.load(std::memory_order_relaxed);
    out[1] = c.spunOut.load(std::memory_order_relaxed);
    out[2] = c.takeOvers.load(std::memory_order_relaxed);
    out[3] = c.maxUs.exchange(0, std::memory_order_relaxed);
    out[4] = c.maxEverUs.load(std::memory_order_relaxed);
}
void WakeCounters(uint64_t out[4]) { out[0] = g_wakeCalls; out[1] = g_wakeNotifies; out[2] = g_wakeNs; out[3] = g_finSleeps; }

// GXV_SPLIT_COPY (see vgx_fesplit.h). Not with GXV_SPLIT=2: the shadow reads the arena's vertices on the player (transforms, rigid merges).
bool CopiesVertices() { return g_on && g_copy && !Verify(); }
uint32_t Issued() { return g_produced; }
void Settle(uint32_t ticket) {
    // (operations not done yet are the last `outstanding` ones written; an older ticket's are done, whatever the wrap-around; a ticket
    // from an earlier frame (all done at its FinishFrame) or an entry never copied (0) at worst costs one Drain)
    const uint32_t outstanding = g_produced - g_done.load(std::memory_order_acquire);
    if (g_produced - ticket >= outstanding) return;
    Drain();
}
const std::vector<uint8_t>& FinishedJoinLog() { return g_joinOut; }
uint32_t* FinishedSigs(size_t records) { return RecSigMode() != 0 && records != 0 && g_sigOut.size() == records ? g_sigOut.data() : nullptr; }
void Counters(int64_t& finisherCpuUs, int64_t& playerWaitNs, uint32_t& frames) {
    finisherCpuUs = g_bCpuUs.load(std::memory_order_relaxed);
    playerWaitNs = g_waitNs.load(std::memory_order_relaxed);
    frames = g_waitFrames.load(std::memory_order_relaxed);
}

void FrameBegin() {
    if (g_run.n) FlushRun(); // (GXV_FXJOIN: FinishFrame has written it out; never more than that frame's jobs)
    if (g_mode < 0) {
        // GXV_SPLIT: see vgx_fesplit.h. (default: on for the PS Vita; off elsewhere, the ARM harness included: there
        // EXTRA_ENV=GXV_SPLIT=1 shows the two threads' instructions apart)
#if defined(__VGX_VITA__) || defined(__vita__)
        const long dflt = 1;
#else
        const long dflt = 0;
#endif
        g_mode = static_cast<int>(EnvInt("GXV_SPLIT", dflt));
        if (g_mode < 0 || g_mode > 2) g_mode = 0;
        g_core = static_cast<int>(EnvInt("GXV_SPLIT_CORE", 1));
        g_pollUs = static_cast<int>(std::min<long>(std::max<long>(EnvInt("GXV_SPLIT_POLL_US", 0), 0), 2000));
        g_phaseWakes = EnvInt("GXV_SPLIT_PHASED", 0) == 1 && !g_pollUs && !std::getenv("GXV_SPLIT_WAKE_JOBS") &&
                       !EnvInt("GXV_FE_TWOCORE", 0);
        g_copy = EnvInt("GXV_SPLIT_COPY", 0) != 0;
    }
    g_finished = false;
    g_framing.store(false, std::memory_order_relaxed);  // (GXV_SPLIT_POLL_US: a frame that ended without FinishFrame stops the polling)
    g_jobs = 0;
    g_sentFs = g_sentVs = -1;
    g_sent.valid = false;
    bool on = g_mode >= 1 && !DiagnosticsInTheWay();
    if (on && !g_started) Start();
    on = on && g_started;
    if (on && V) V->ResetFrame();
    g_on = on;
#if !defined(VGX_CLONE_B)
    two::Init(); // (GXV_FE_TWOCORE)
#endif
}

void Proj(bool stale) {
    uint32_t* p = Begin(OP_PROJ, 8);
    p[0] = stale ? 1u : 0u;
    CopyWords(p + 1, &g.xfReg[0x20], 7);
    End(8);
    if (Verify()) {
        BlockCtx c = ShadowBlocks(stale);
        BuildProjC(c, g);
    }
}

// GXV_RSMEMO (default 1): MtxReads is a function of the vertex key (its id: the registry's keys never change), the CPU-transform flag,
// the matrix index registers and the post-matrix indices (XF 0x1050..0x1057); a draw after another with the same of all these (every
// shape of a model after its first: only the matrices themselves change) takes the rows the last one worked out. 0: always worked out.
struct MtxReadsMemo {
    bool valid = false, soft = false;
    uint16_t vsId = 0;
    uint32_t a = 0, b = 0, postIdx[8] = {};
    uint64_t pos = 0, post = 0, used = 0;
    uint32_t nrm = 0, n = 0; // (n: the operation's length, from the row counts: popcount is a library call on the console's processor)
} g_mrMemo;
bool RsMemoOn() {
    const bool on = VGX_KNOB(EnvInt("GXV_RSMEMO", 1) != 0) != 0;
    return on;
}
uint64_t Mtx(uint16_t vsId, const VsKey& vs, bool soft, bool stale) {
    SendVs(vsId, vs);
    uint64_t pos, post, used;
    uint32_t nrm;
    uint32_t n;
    MtxReadsMemo& mm = g_mrMemo;
    if (mm.valid && mm.vsId == vsId && mm.soft == soft && mm.a == g.matIdxA && mm.b == g.matIdxB && SameWords(mm.postIdx, &g.xfReg[0x50], 8)) {
        pos = mm.pos; post = mm.post; used = mm.used; nrm = mm.nrm; n = mm.n;
    } else {
        MtxReads(g, vs, soft, pos, nrm, post, used);
        n = 18 + 4 * static_cast<uint32_t>(__builtin_popcountll(pos)) + 3 * static_cast<uint32_t>(__builtin_popcount(nrm)) +
            4 * static_cast<uint32_t>(__builtin_popcountll(post));
        if (RsMemoOn()) {
            mm.valid = true; mm.vsId = vsId; mm.soft = soft; mm.a = g.matIdxA; mm.b = g.matIdxB;
            CopyWords(mm.postIdx, &g.xfReg[0x50], 8);
            mm.pos = pos; mm.post = post; mm.used = used; mm.nrm = nrm; mm.n = n;
        }
    }
    uint64_t sPos = pos, sPost = post;
    uint32_t sNrm = nrm;
#if !defined(VGX_CLONE_B)
    if (MtxDeltaOn() && !two::On()) {
        MtxSent& ms = g_mtxSent;
        // FEGX-O2: only rows never sent or modified since last OP_MTX send need memcmp/copy.
        const uint64_t checkPos = pos & (~ms.pos | g_mtxPosUnsent);
        const uint32_t checkNrm = nrm & (~ms.nrm | g_mtxNrmUnsent);
        const uint64_t checkPost = post & (~ms.post | g_mtxPostUnsent);
        sPos = 0; sNrm = 0; sPost = 0;
        uint32_t k = 0;
        for (uint64_t m = checkPos; m; m &= m - 1) {
            const unsigned r = static_cast<unsigned>(__builtin_ctzll(m));
            if (!(ms.pos >> r & 1) || std::memcmp(ms.xfPos[r], g.xfPos[r], 16) != 0) {
                std::memcpy(ms.xfPos[r], g.xfPos[r], 16);
                ms.pos |= 1ull << r;
                sPos |= 1ull << r;
                ++k;
            }
        }
        g_mtxPosUnsent &= ~checkPos;
        uint32_t k3 = 0;
        for (uint32_t m = checkNrm; m; m &= m - 1) {
            const unsigned r = static_cast<unsigned>(__builtin_ctz(m));
            if (!(ms.nrm >> r & 1) || std::memcmp(ms.xfNrm[r], g.xfNrm[r], 12) != 0) {
                std::memcpy(ms.xfNrm[r], g.xfNrm[r], 12);
                ms.nrm |= 1u << r;
                sNrm |= 1u << r;
                ++k3;
            }
        }
        g_mtxNrmUnsent &= ~checkNrm;
        uint32_t k2 = 0;
        for (uint64_t m = checkPost; m; m &= m - 1) {
            const unsigned r = static_cast<unsigned>(__builtin_ctzll(m));
            if (!(ms.post >> r & 1) || std::memcmp(ms.xfPost[r], g.xfPost[r], 16) != 0) {
                std::memcpy(ms.xfPost[r], g.xfPost[r], 16);
                ms.post |= 1ull << r;
                sPost |= 1ull << r;
                ++k2;
            }
        }
        g_mtxPostUnsent &= ~checkPost;
        n = 18 + 4 * k + 3 * k3 + 4 * k2;
    } else {
        g_mtxSent.pos = 0; g_mtxSent.post = 0; g_mtxSent.nrm = 0;
        g_mtxPosUnsent = ~0ull; g_mtxNrmUnsent = ~0u; g_mtxPostUnsent = ~0ull;
    }
#endif
    uint32_t* p = Begin(OP_MTX, n);
    p[0] = (soft ? 1u : 0u) | (stale ? 2u : 0u);
    p[1] = g.matIdxA;
    p[2] = g.matIdxB;
    CopyWords(p + 3, &g.xfReg[0x50], 8);
    p[11] = static_cast<uint32_t>(sPos);
    p[12] = static_cast<uint32_t>(sPos >> 32);
    p[13] = sNrm;
    p[14] = static_cast<uint32_t>(sPost);
    p[15] = static_cast<uint32_t>(sPost >> 32);
    p[16] = static_cast<uint32_t>(used);
    p[17] = static_cast<uint32_t>(used >> 32);
    uint32_t* q = p + 18;
    for (uint64_t m = sPos; m; m &= m - 1, q += 4) CopyWords(q, g.xfPos[__builtin_ctzll(m)], 4);
    for (uint32_t m = sNrm; m; m &= m - 1, q += 3) CopyWords(q, g.xfNrm[__builtin_ctz(m)], 3);
    for (uint64_t m = sPost; m; m &= m - 1, q += 4) CopyWords(q, g.xfPost[__builtin_ctzll(m)], 4);
    End(n);
    if (Verify()) {
        BlockCtx c = ShadowBlocks(stale);
        if (BuildMtxC(c, g, vs, soft) != used) ++V->rowMismatches;
    }
    return used;
}

void Light(uint16_t vsId, const VsKey& vs, bool stale) {
    SendVs(vsId, vs);
    const int nvec = UniformPacking() ? VsLightCount(vs) : 44;
    const uint32_t nl = static_cast<uint32_t>((nvec - 4) / 5);
    const uint32_t n = 6 + 16 * nl;
    uint32_t* p = Begin(OP_LIGHT, n);
    p[0] = stale ? 1u : 0u;
    CopyWords(p + 1, &g.xfReg[0x0A], 4);
    p[5] = nl;
    for (uint32_t i = 0; i < nl; ++i) CopyWords(p + 6 + i * 16, g.xfLight[i], 16);
    End(n);
    if (Verify()) {
        BlockCtx c = ShadowBlocks(stale);
        BuildLightC(c, g, vs);
    }
}

void Tev(uint16_t fsId, const FsKey& fs, const uint16_t texW[8], const uint16_t texH[8], bool fold, bool stale) {
    SendFs(fsId, fs);
    const uint32_t n0 = FixLodBias() ? 78u : 62u;
    const bool su = fs.numIndStages != 0 && FixSuScale(); // (GXV_FIX_SUSCALE: 16 words more, only for a key with an indirect lookup)
    const uint32_t n = n0 + (su ? 16u : 0u);
    uint32_t* p = Begin(OP_TEV, n);
    p[0] = (fold ? 1u : 0u) | (stale ? 2u : 0u) | (su ? 4u : 0u);
    for (int m = 0; m < 8; ++m) p[1 + m] = texW[m] | (static_cast<uint32_t>(texH[m]) << 16);
    CopyWords(p + 9, g.tevReg, 16);
    CopyWords(p + 25, g.tevKonst, 16);
    CopyWords(p + 41, &g.bp[0x06], 9);
    p[50] = g.bp[0x25];
    p[51] = g.bp[0x26];
    p[52] = g.bp[0x42];
    CopyWords(p + 53, &g.bp[0xEE], 7);
    p[60] = g.xfReg[0x1C]; // (viewport z scale and offset: the vertex-fog coefficients, GXV_FOGVTX)
    p[61] = g.xfReg[0x1F];
    if (FixLodBias())
        for (unsigned m = 0; m < 8; ++m) {
            p[62 + m] = g.bp[fixes::TexMode0Reg(m)];
            p[70 + m] = g.bp[fixes::TexMode1Reg(m)];
        }
    if (su) CopyWords(p + n0, &g.bp[0x30], 16);
    End(n);
    if (Verify()) {
        BlockCtx c = ShadowBlocks(stale);
        BuildTevC(c, g, fs, texW, texH, fold);
    }
}

// GXV_FE_PARALLEL (vgx_fepar.h): `fn` runs with `n` words copied here, in the operations' order, on whichever thread runs them (the
// finishing thread, or the player at a Drain), never on two at once.
void Call(CallFn fn, const uint32_t* w, uint32_t n) {
    uint32_t* p = Begin(OP_CALL, n + 2);
    const uint64_t f = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(fn));
    p[0] = static_cast<uint32_t>(f);
    p[1] = static_cast<uint32_t>(f >> 32);
    CopyWords(p + 2, w, n);
    End(n + 2);
}
bool OffThreadOk() { return g_on && !Verify(); }

void Copy(size_t offset, const uint8_t* src, uint32_t bytes) {
    uint8_t* const v = Pending().vtx.data() + offset;
    uint32_t* p = Begin(OP_COPY, 5);
    const uint64_t d = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(v)), from = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(src));
    p[0] = static_cast<uint32_t>(d);
    p[1] = static_cast<uint32_t>(d >> 32);
    p[2] = static_cast<uint32_t>(from);
    p[3] = static_cast<uint32_t>(from >> 32);
    p[4] = bytes;
    End(5);
}

void Xform(size_t offset, uint32_t count, uint32_t layoutMask) {
    CmdBuf& buf = Pending();
    uint8_t* const v = buf.vtx.data() + offset;
    const uint32_t pi = g.matIdxA & 0x3F;
    const float* m = g.xfPos[pi < 62 ? pi : 61];
    const float* nm = g.xfNrm[(pi & 31) < 30 ? (pi & 31) : 29];
    const bool nrm = (layoutMask & VL_NRM) != 0;
    if (Verify()) {
        // (the expected bytes: the same transform, here, on a copy)
        const VtxLayout L = MakeLayout(layoutMask);
        const uint32_t bytes = count * L.stride;
        const size_t at = V->xfData.size();
        V->xfData.insert(V->xfData.end(), v, v + bytes);
        SoftTransformWith(V->xfData.data() + at, count, L, m, nm);
        V->xf.push_back(Shadow::Xf{offset, bytes, at, L.stride});
    }
    const uint32_t n = 16 + (nrm ? 9u : 0u);
    uint32_t* p = Begin(OP_XFORM, n);
    const uint64_t a = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(v));
    p[0] = static_cast<uint32_t>(a);
    p[1] = static_cast<uint32_t>(a >> 32);
    p[2] = count;
    p[3] = layoutMask;
    CopyWords(p + 4, m, 12);
    if (nrm) CopyWords(p + 16, nm, 9);
    End(n);
}

uint32_t Job(const DrawJob& j, const DrawStateRef& st) {
    if (Verify()) {
        ShadowSync(Pending().cmds);
        V->scan = Pending().cmds.size() + 1; // (the placeholder the caller pushes next)
        FinishCtx c{&V->draws, &V->idx, &V->cmds, V->blockOff, &V->lastDraw, &V->lastRecSerial, &V->records, false, &V->uni, &V->rig, &V->vtxLog,
                    RigidMergeLearnMax() ? &V->joinLog : nullptr};
        V->results.push_back(FinishAny(c, j, st, V->results));
    }
    if (FxJoinMode() == 1 && j.kind == JOB_DYNAMIC && j.idxCount <= 0xFFFFu) { // (a run's job keeps its index count in 16 bits)
        // (GXV_FXJOIN: into the run when its OP_STATE would be a no-op and it is the run's job but for its own fields; else a run of its own)
        if (g_run.n && g_run.n < kRunMax && g_sent.valid && g_sent.serial == st.serial && g_sent.vsId == st.vsId && g_sent.useFs == st.useFs &&
            g_sent.texMask == st.texMask) {
            if (RunTakes(j)) {
                SubOf(j, g_run.sub[g_run.n++]);
                return g_jobs++;
            }
        }
        if (g_run.n) FlushRun();
        SendState(st);
        g_run.base = j;
        SubOf(j, g_run.sub[0]);
        g_run.n = 1;
        return g_jobs++;
    }
    SendState(st);
    CopyWords(Begin(OP_JOB, kJobWords), &j, kJobWords);
    End(kJobWords);
    // (GXV_SPLIT_PUBLISH: the operations are made visible to the finishing thread every n jobs, not after each: a release store is a
    // barrier on ARM, which waits for every store before it, the cache lines of the operations just written among them, which the
    // finishing thread on the other core reads as they come; the same operations in the same order, a few jobs later)
    if (++g_jobsSincePublish >= PublishEvery()) {
        g_jobsSincePublish = 0;
        Publish();
    }
    WakeCounted(1);
    return g_jobs++;
}

namespace {
void FlushRun() {
    const uint32_t n = g_run.n;
    g_run.n = 0; // (first: Begin below must not flush again)
    if (n == 1) {
        DrawJob j = g_run.base;
        ApplySub(j, g_run.sub[0]);
        CopyWords(Begin(OP_JOB, kJobWords), &j, kJobWords);
        End(kJobWords);
    } else {
        const uint32_t words = 1 + kJobWords + n * kSubWords;
        uint32_t* p = Begin(OP_JOBS, words);
        p[0] = n;
        CopyWords(p + 1, &g_run.base, kJobWords);
        CopyWords(p + 1 + kJobWords, &g_run.sub[0][0], n * kSubWords);
        End(words);
        g_runJobs += n;
        ++g_runOps;
    }
    // (the publication and the wake-up as Job had them, counted in jobs)
    g_jobsSincePublish += n;
    if (g_jobsSincePublish >= PublishEvery()) {
        g_jobsSincePublish = 0;
        Publish();
    }
    WakeCounted(n);
}
// hitch30: FinishFrame found the reader held by the finishing thread (it is in a batch of at most 32 operations, a few dozen
// microseconds). The old loop spun on the exchange for good (its std::this_thread::yield() is empty on the console), which on a core
// the finishing thread has to share (a stock console: GXV_STOCK_SIM=1, workers and render thread on core 1) can burn the game thread's
// slice. Now: spin GXV_BOUND_SPIN_US (default 100; 0 = the old spin), then sleep on g_cvA as Drain does (the finishing thread
// notifies it when it lets go; 1 ms bound). Not a take-over: the reader is the finishing thread's until its batch ends.
void TakeReaderBounded() {
    const int64_t t0 = NowNs();
    const int64_t bound = static_cast<int64_t>(BoundSpinUs()) * 1000;
    bool out = false;
    for (unsigned spins = 1;; ++spins) {
        if (!g_busy.load(std::memory_order_relaxed) && !g_busy.exchange(true, std::memory_order_acquire)) break;
        if (bound == 0) continue; // (the old spin)
        if (!out) {
            if ((spins & 15u) != 0 || NowNs() - t0 < bound) continue; // (the clock is a kernel call on the console: every 16 polls)
            out = true;
        }
        g_aWaiting.store(true, std::memory_order_seq_cst);
        if (g_busy.load(std::memory_order_seq_cst)) {
#ifdef __vita__
            if (g_semA >= 0) {
                SceUInt to = 1000;
                sceKernelWaitSema(g_semA, 1, &to);
            } else
#endif
            {
                std::unique_lock<std::mutex> lk(g_mtx);
                g_cvA.wait_for(lk, std::chrono::milliseconds(1), [] { return !g_busy.load(std::memory_order_acquire); });
            }
        }
        g_aWaiting.store(false, std::memory_order_relaxed);
    }
    NoteSpin(0, NowNs() - t0, out, false);
}
} // namespace

void FxJoinCounters(uint64_t out[2]) { out[0] = g_runJobs; out[1] = g_runOps; }
void KeyIdCounters(uint64_t out[4]) { for (int i = 0; i < 4; ++i) out[i] = g_keyIdSends[i]; }

void BeforeArenaGrow(const std::vector<uint8_t, NoInitAlloc<uint8_t>>&, size_t) {
    ++g_grows;
    Drain();
}

void FinishFrame(CmdBuf& buf) {
    if (!g_on || g_finished) return;
    g_finished = true;
    g_framing.store(false, std::memory_order_relaxed);  // (GXV_SPLIT_POLL_US: the finishing thread waits on g_cvB between frames)
    const int64_t waitBefore = g_phaseWakes ? g_waitNs.load(std::memory_order_relaxed) : 0;
    Drain();
    if (g_phaseWakes) {
        static unsigned pictures = 0, phased = 0;
        static uint64_t calls = 0, notified = 0;
        phased += g_wakePlan.tail != 0;
        g_wakePlan.finish(g_jobs, g_waitNs.load(std::memory_order_relaxed) - waitBefore);
        if (++pictures == 300) {
            Log("split-phased: %u of 300 pictures, %llu wake calls, %llu notifications", phased,
                static_cast<unsigned long long>(g_wakeCalls - calls), static_cast<unsigned long long>(g_wakeNotifies - notified));
            calls = g_wakeCalls;
            notified = g_wakeNotifies;
            pictures = phased = 0;
        }
    }
    g_waitFrames.fetch_add(1, std::memory_order_relaxed);
    // (everything is done; the reader is taken so that the finishing thread cannot touch its state while it is handed over)
    if (g_busy.exchange(true, std::memory_order_acquire)) TakeReaderBounded(); // (it is between two batches: it lets go at once)
    if (V) ShadowSync(buf.cmds);
    // The placeholders become the records the finishing thread made (or go: merged).
    std::vector<Cmd>& cmds = buf.cmds;
    size_t o = 0;
    for (size_t i = 0; i < cmds.size(); ++i) {
        Cmd c = cmds[i];
        if (c.type == CMD_DRAW) {
            if (c.arg >= F->results.size()) {
                Log("fesplit: placeholder %u of %" VGX_PRIZU " jobs (frame %llu)", c.arg, F->results.size(), static_cast<unsigned long long>(CurrentFrame()));
                continue;
            }
            const uint32_t r = F->results[c.arg];
            if (r == ~0u) continue;
            c.arg = r;
        }
        cmds[o++] = c;
    }
    cmds.resize(o);
    if (V) Compare(buf);
    std::swap(buf.draws, F->draws);
    std::swap(buf.idx, F->idx);
    std::swap(buf.uni, F->uni);
    g_joinOut.swap(F->joinLog);
    g_sigOut.swap(F->sigs);
    stats::Cur().drawCalls += F->records;
    F->ResetFrame();
    fepar::FrameFinished(CurrentFrame()); // (GXV_FE_PARALLEL: the reader is held: what the operations counted is the player's to read)
    g_busy.store(false, std::memory_order_seq_cst);
    if (g_bBusyWait.load(std::memory_order_seq_cst)) SignalFinisher();
}

// ---- GXV_FE_TWOCORE (vgx_twocore.cpp): the player's sent state for the hand-over; the second worker's chain of operations
extern "C" int VGX2_SIDE(split_objs)(Vgx2Obj* out) {
    int n = 0;
    out[n++] = Vgx2Obj{&g_sentFs, static_cast<uint32_t>(sizeof g_sentFs)};
    out[n++] = Vgx2Obj{&g_sentVs, static_cast<uint32_t>(sizeof g_sentVs)};
    out[n++] = Vgx2Obj{&g_sent, static_cast<uint32_t>(sizeof g_sent)};
    return n;
}
#if defined(VGX_CLONE_B)
// A segment's operations: a chain of its own, from the player's pool; job numbers from 0.
extern "C" void vgx2_b_split_begin(void) {
    g_on = true;
    g_jobs = 0;
    g_sentFs = g_sentVs = -1;
    g_sent.valid = false;
    std::memset(g_fsKept, 0, sizeof g_fsKept); // (GXV_FECUT_KEYID: a key is sent whole the first time in each segment)
    std::memset(g_vsKept, 0, sizeof g_vsKept);
    g_run.n = 0;
    g_firstChunk = g_wr = TakeChunk();
    g_wrPos = 0;
    g_produced = 0;
}
extern "C" void vgx2_b_split_end(Vgx2Seg* s) {
    if (g_run.n) FlushRun();
    if (!g_produced) {
        GiveChunk(g_firstChunk);
        s->firstChunk = s->lastChunk = nullptr;
    } else {
        s->firstChunk = g_firstChunk;
        s->lastChunk = g_wr;
    }
    s->lastPos = g_wrPos;
    s->ops = g_produced;
    s->jobs = g_jobs;
    g_firstChunk = g_wr = nullptr;
    g_produced = 0;
    g_on = false;
}
extern "C" void vgx2_b_split_drop(void) {
    for (Chunk* c = g_firstChunk; c;) {
        Chunk* nx = c == g_wr ? nullptr : c->next;
        GiveChunk(c);
        c = nx;
    }
    g_firstChunk = g_wr = nullptr;
    g_produced = 0;
    g_on = false;
}
#else
extern "C" void* vgx2_take_chunk(void) { return TakeChunk(); }
extern "C" void vgx2_give_chunk(void* c) { GiveChunk(static_cast<Chunk*>(c)); }
// The second worker's operations go into the stream here, after the player's own: the finishing thread runs them in that order. Returns
// the player's jobs before them (the segment's job numbers count from there).
extern "C" uint32_t vgx2_a_split_splice(void* first, void* last, uint32_t lastPos, uint32_t ops, uint32_t jobs) {
    const uint32_t base = g_jobs;
    if (!first || !ops) return base;
    if (g_run.n) FlushRun();
    // (Begin always leaves the word for an OP_NEXT)
    g_wr->next = static_cast<Chunk*>(first);
    g_wr->w[g_wrPos] = OP_NEXT;
    ++g_produced;
    g_wr = static_cast<Chunk*>(last);
    g_wrPos = lastPos;
    g_produced += ops;
    g_jobs += jobs;
    g_jobsSincePublish = 0;
    Wake(false);
    return base;
}
extern "C" void vgx2_a_split_drop(void* first) {
    for (Chunk* c = static_cast<Chunk*>(first); c;) {
        Chunk* nx = c->next;
        GiveChunk(c);
        c = nx;
    }
}
extern "C" int vgx2_a_split_on(void) { return g_on && g_started && !Verify() ? 1 : 0; }
#endif
} // namespace split
} // namespace vgx

// GXV_FE_PARALLEL: the decode on the finishing thread (vgx_fepar.h), compiled with the operations it rides on (every build and host
// test that links the split links it).
#include "vgx_fepar_impl.h"
#if !defined(VGX_CLONE_B)
// GXV_FE_TWOCORE: the player's side of the two-core front end (vgx_twocore.h), compiled here for the same reason.
#include "vgx_twocore_impl.h"
#endif
