// ---- GXV_BE_PREP: a draw's uniform images made ahead of the back end, on a helper core (from the Melee HD port's renderer).
//
// The back end's draw costs are dominated by the uniform path: the front end's blocks (CmdBuf::uni, written on another core) are compared with and
// copied into vitaGL's per-program buffers, and vitaGL then copies the whole buffer into its uniform ring. But a draw whose record carries every block its program
// reads has images (one per stage) that depend on nothing except the command buffer and the program's uniform layout. So another core can
// write them straight into ring memory, once, in any order, while the back end is still planning the picture; the back end only points sceGxm at them.
//
//   - The worker reads the command buffer (constant while it is executed) and a table of recipes (constant while a job runs). No GL, no back-end state.
//   - The back end NEVER waits for an image: a draw that is not ready goes the ordinary way. It waits only at the end of the buffer, for the
//     draw the worker is in the middle of (the buffer goes back to the front end then).
//   - The helper never works behind the back end: held up by a thread above it, it goes on kLead draws ahead of where the back end is (Reached).
//   - A draw with a block missing, an unknown program or no room left has no image: ordinary way.
//
// This header is plain C++ (no GL, no console calls) so that tests/be_prep_test.cpp runs all of it, threads included. vgx_be_prep.inc is the back end's side.
#pragma once
#include "vgx_cmd.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define VGX_BEPREP_NEON 1
#endif

namespace vgx::beprep {
constexpr uint32_t kMaxRecipes = 512, kSlots = 2048, kMaxPieces = 7, kPublish = 4, kTick = 32, kLead = 8;

// One uniform array of a program: rows (vec4) of block `block`, from word `skip` on (or the listed rows), to byte `dst` of the stage's image.
struct Piece {
    uint8_t block = 0, stage = 0; // stage 0 vertex, 1 fragment
    uint8_t half = 0;             // the program holds half floats (8 bytes a row)
    uint8_t us = 0;               // which uniform (US_*), for a back end that gives it through GL
    uint16_t n = 0, dst = 0;      // rows; byte offset in the image
    uint16_t skip = 0, span = 0;  // first word in the block; words of the block read, from its start
    const uint8_t* rows = nullptr; // null: rows 0..n-1; else row i of the array is row rows[i] of the block
};
struct Recipe {
    uint32_t key = 0;   // vsId << 16 | fsId
    uint32_t owner = 0; // GL program name and link serial: the back end checks them against the program it is about to draw with
    uint64_t link = 0;
    uint32_t bytes[2] = {0, 0}; // image sizes (vertex, fragment)
    const uint8_t* own[2] = {nullptr, nullptr}; // (console) the GL library's own buffers of the program: read by the back end's check only
    uint8_t pieces = 0;
    bool off = false; // never prepared (a draw left one of its blocks out)
    bool gap[2] = {false, false}; // the image has bytes no piece writes (Seal): given as zeros, which is what the GL library's own buffer holds there
    Piece pc[kMaxPieces];
    uint8_t rowsLt[44] = {}, rowsTev[32] = {};
    void Seal() { // (once the pieces and sizes are in; no two pieces overlap)
        uint32_t sum[2] = {0, 0};
        for (uint32_t k = 0; k < pieces; ++k) sum[pc[k].stage] += pc[k].n * (pc[k].half ? 8u : 16u);
        for (int s = 0; s < 2; ++s) gap[s] = sum[s] != bytes[s];
    }
};
enum Why : uint32_t { kNone = 0, kNoRecipe, kMissing, kRange, kFull, kPassed }; // Image::why when there is no image
struct Image {
    const uint8_t* img[2] = {nullptr, nullptr};
    uint32_t recipe = 0; // index + 1; 0: no image
    uint32_t why = kNone;    // low byte: Why; kMissing: the recipe's index + 1 above it
};
using HalfFn = void (*)(uint16_t* dst, const float* src, uint32_t rows); // float rows -> half rows, as the GL library converts them

class Table { // changed only while no job runs
public:
    ~Table() { delete[] r_; }
    void Clear() { std::memset(slot_, 0, sizeof slot_); count_ = 0; }
    int Find(uint32_t key) const {
        for (uint32_t h = Hash(key);; h = (h + 1) & (kSlots - 1)) {
            const uint16_t s = slot_[h];
            if (!s) return -1;
            if (r_[s - 1].key == key) return s - 1;
        }
    }
    // The recipe for `key`, a new one when there is none; null when the table is full (the caller clears it).
    Recipe* Put(uint32_t key) {
        const int at = count_ ? Find(key) : -1;
        if (at >= 0) return &r_[at];
        if (count_ >= kMaxRecipes) return nullptr;
        if (!r_) r_ = new Recipe[kMaxRecipes];
        uint32_t h = Hash(key);
        while (slot_[h]) h = (h + 1) & (kSlots - 1);
        r_[count_] = Recipe{};
        r_[count_].key = key;
        slot_[h] = static_cast<uint16_t>(++count_);
        return &r_[count_ - 1];
    }
    Recipe& At(uint32_t i) { return r_[i]; }
    const Recipe& At(uint32_t i) const { return r_[i]; }
    uint32_t Count() const { return count_; }
private:
    static uint32_t Hash(uint32_t key) { return (key * 2654435761u) >> 21; }
    uint16_t slot_[kSlots] = {};
    Recipe* r_ = nullptr;
    uint32_t count_ = 0;
};
static_assert(kSlots == 1u << (32 - 21), "Table::Hash gives a slot");

inline void Pld(const void* p) { __builtin_prefetch(p, 0, 3); }
// n rows of 16 bytes. The destination may be write-combined memory: written once, upwards, never read.
inline void CopyRows(uint8_t* dst, const float* src, uint32_t n) {
#ifdef VGX_BEPREP_NEON
    float* d = reinterpret_cast<float*>(dst);
    for (; n >= 2; n -= 2, src += 8, d += 8) {
        Pld(src + 24);
        const float32x4_t a = vld1q_f32(src), b = vld1q_f32(src + 4);
        vst1q_f32(d, a);
        vst1q_f32(d + 4, b);
    }
    if (n) vst1q_f32(d, vld1q_f32(src));
#else
    std::memcpy(dst, src, static_cast<size_t>(n) * 16u);
#endif
}
inline bool SameRows(const float* a, const float* b, uint32_t n) {
#ifdef VGX_BEPREP_NEON
    for (; n; --n, a += 4, b += 4) {
        const uint32x4_t x = veorq_u32(vreinterpretq_u32_f32(vld1q_f32(a)), vreinterpretq_u32_f32(vld1q_f32(b)));
        const uint32x2_t y = vorr_u32(vget_low_u32(x), vget_high_u32(x));
        if (vget_lane_u64(vreinterpret_u64_u32(y), 0) != 0) return false;
    }
    return true;
#else
    return std::memcmp(a, b, static_cast<size_t>(n) * 16u) == 0;
#endif
}
inline void PieceWrite(const Piece& p, const float* block, uint8_t* img, HalfFn half) {
    uint8_t* const d = img + p.dst;
    if (!p.rows) {
        if (p.half) half(reinterpret_cast<uint16_t*>(d), block + p.skip, p.n);
        else CopyRows(d, block + p.skip, p.n);
        return;
    }
    alignas(16) float tmp[44 * 4];
    if (p.half) {
        for (uint32_t i = 0; i < p.n; ++i) CopyRows(reinterpret_cast<uint8_t*>(tmp + i * 4), block + p.rows[i] * 4u, 1);
        half(reinterpret_cast<uint16_t*>(d), tmp, p.n);
    } else {
        for (uint32_t i = 0; i < p.n; ++i) CopyRows(d + i * 16u, block + p.rows[i] * 4u, 1);
    }
}
inline bool PieceSame(const Piece& p, const float* a, const float* b) {
    if (!p.rows) return SameRows(a + p.skip, b + p.skip, p.n);
    for (uint32_t i = 0; i < p.n; ++i)
        if (!SameRows(a + p.rows[i] * 4u, b + p.rows[i] * 4u, 1)) return false;
    return true;
}

struct PrepStats { uint32_t made = 0, reused = 0, noRecipe = 0, missing = 0, range = 0, full = 0, bytes = 0; };

// Makes images for one thread: its own piece of ring memory and its own memory of what it made last for each program in this job.
class Builder {
public:
    ~Builder() { delete[] memo_; }
    void Begin(const Table& t, const float* uni, size_t words, uint8_t* mem, uint32_t cap, HalfFn half) {
        if (!memo_) memo_ = new Memo[kMaxRecipes];
        if (++job_ == 0) { for (uint32_t i = 0; i < kMaxRecipes; ++i) memo_[i].job[0] = memo_[i].job[1] = 0; job_ = 1; }
        t_ = &t; u_ = uni; un_ = words; mem_ = mem; cap_ = cap; used_ = 0; half_ = half; lastKey_ = 0; lastAt_ = -1;
        st = PrepStats{};
    }
    // The blocks of a draw that is built soon, asked for now (its record must be warm).
    void Hint(const DrawRec& d) const {
        const int at = Lookup(d);
        if (at < 0) return;
        const Recipe& r = t_->At(static_cast<uint32_t>(at));
        for (uint32_t k = 0; k < r.pieces; ++k) {
            const uint32_t off = d.ublock[r.pc[k].block];
            if (off >= un_) continue; // (kNoBlock too)
            for (uint32_t w = 0; w < r.pc[k].span && w < 64; w += 8) Pld(u_ + off + w);
        }
    }
    bool Build(const DrawRec& d, Image& out) {
        const int at = Lookup(d);
        if (at < 0) { ++st.noRecipe; return No(out, kNoRecipe); }
        const uint32_t key = (static_cast<uint32_t>(d.vsId) << 16) | d.fsId;
        lastKey_ = key; lastAt_ = at;
        const Recipe& r = t_->At(static_cast<uint32_t>(at));
        if (r.off) { ++st.missing; return No(out, kNone); }
        for (uint32_t k = 0; k < r.pieces; ++k) {
            const uint32_t off = d.ublock[r.pc[k].block];
            if (off == kNoBlock) { ++st.missing; return No(out, kMissing | (static_cast<uint32_t>(at) + 1u) << 8); }
            if (off > un_ || r.pc[k].span > un_ - off) { ++st.range; return No(out, kRange); }
        }
        Memo& m = memo_[at];
        Image im;
        for (uint32_t s = 0; s < 2; ++s) {
            if (!r.bytes[s]) continue;
            if (m.job[s] == job_ && SameStage(r, s, d, m)) { im.img[s] = m.img[s]; ++st.reused; continue; }
            const uint32_t need = (r.bytes[s] + 15u) & ~15u;
            if (need > cap_ - used_) { ++st.full; return No(out, kFull); }
            uint8_t* const img = mem_ + used_;
            used_ += need;
            if (__builtin_expect(r.gap[s], 0)) std::memset(img, 0, r.bytes[s]);
            for (uint32_t k = 0; k < r.pieces; ++k)
                if (r.pc[k].stage == s) { const uint32_t off = d.ublock[r.pc[k].block]; PieceWrite(r.pc[k], u_ + off, img, half_); m.off[k] = off; }
            m.job[s] = job_;
            m.img[s] = img;
            im.img[s] = img;
            ++st.made;
            st.bytes += need;
        }
        im.recipe = static_cast<uint32_t>(at) + 1u;
        out = im;
        return true;
    }
    uint32_t Used() const { return used_; }
    PrepStats st;
private:
    struct Memo { uint32_t job[2] = {0, 0}; uint32_t off[kMaxPieces] = {}; const uint8_t* img[2] = {nullptr, nullptr}; };
    int Lookup(const DrawRec& d) const {
        const uint32_t key = (static_cast<uint32_t>(d.vsId) << 16) | d.fsId;
        return lastAt_ >= 0 && key == lastKey_ ? lastAt_ : t_->Find(key);
    }
    static bool No(Image& out, uint32_t why) { out = Image{}; out.why = why; return false; }
    // The stage's last image holds this draw's values: the same blocks, or other blocks with the same bytes.
    bool SameStage(const Recipe& r, uint32_t s, const DrawRec& d, Memo& m) const {
        for (uint32_t k = 0; k < r.pieces; ++k)
            if (r.pc[k].stage == s && m.off[k] != d.ublock[r.pc[k].block] && !PieceSame(r.pc[k], u_ + m.off[k], u_ + d.ublock[r.pc[k].block])) return false;
        return true;
    }
    const Table* t_ = nullptr;
    const float* u_ = nullptr;
    size_t un_ = 0;
    uint8_t* mem_ = nullptr;
    uint32_t cap_ = 0, used_ = 0, job_ = 0, lastKey_ = 0;
    int lastAt_ = -1;
    HalfFn half_ = nullptr;
    Memo* memo_ = nullptr;
};

// The memory the GPU will read must be written out before the image is published (the ring is write-combined: a plain release store does not drain it).
inline void WriteOut() {
#if defined(__arm__)
    __asm__ volatile("dsb" ::: "memory");
#endif
}

// One job (a command buffer's draws) handed from the back end to the worker.
class Job {
public:
    enum State : uint32_t { kIdle, kPosted, kRunning };
    ~Job() { delete[] img_; }
    // Back end; only when the last job was finished (Finish returned true).
    void Post(const Table& t, const DrawRec* d, uint32_t n, const float* uni, size_t words, uint8_t* mem, uint32_t cap, HalfFn half) {
        if (n > imgCap_) { delete[] img_; imgCap_ = n + n / 2 + 64; img_ = new Image[imgCap_]; }
        t_ = &t; d_ = d; n_ = n; u_ = uni; un_ = words; mem_ = mem; cap_ = cap; half_ = half;
        seen_ = 0;
        done_.store(0, std::memory_order_relaxed);
        cancel_.store(false, std::memory_order_relaxed);
        reached_.store(0, std::memory_order_relaxed);
        passed_ = 0;
        state_.store(kPosted, std::memory_order_release);
    }
    // Worker, once per wake-up. A wake-up whose job was taken back does nothing. `tick()` is called every kTick draws, between two draws (the fourth core's
    // yield rule, port/core3_budget.h: it may sleep there).
    template <class Tick>
    void Work(Tick&& tick) {
        uint32_t want = kPosted;
        if (!state_.compare_exchange_strong(want, kRunning, std::memory_order_acquire, std::memory_order_relaxed)) return;
        b_.Begin(*t_, u_, un_, mem_, cap_, half_);
        uint32_t i = 0;
        for (; i < n_; ++i) {
            if (cancel_.load(std::memory_order_relaxed)) break;
            // (the back end has drawn this many: images of draws behind it are wasted work. The order of the draws can differ from the records' by an opaque sort,
            // so a few of the records passed over may still be drawn: they have no image and go the ordinary way)
            const uint32_t at = reached_.load(std::memory_order_relaxed);
            if (__builtin_expect(at > i, 0)) {
                const uint32_t to = at + kLead < n_ ? at + kLead : n_;
                passed_ += to - i;
                for (; i < to; ++i) { img_[i] = Image{}; img_[i].why = kPassed; }
                WriteOut();
                done_.store(i, std::memory_order_release);
                if (i >= n_) break;
            }
            // (two stages ahead: the record, then the blocks it names)
            if (i + 4 < n_) { const char* r = reinterpret_cast<const char*>(d_ + i + 4); Pld(r); Pld(r + 32); Pld(r + 64); }
            if (i + 2 < n_ && d_[i + 2].idxCount) b_.Hint(d_[i + 2]);
            if (d_[i].idxCount) b_.Build(d_[i], img_[i]);
            else img_[i] = Image{};
            if ((i + 1) % kPublish == 0) { WriteOut(); done_.store(i + 1, std::memory_order_release); }
            if ((i + 1) % kTick == 0) tick();
        }
        WriteOut();
        done_.store(i, std::memory_order_release);
        state_.store(kIdle, std::memory_order_release);
    }
    void Work() { Work([] {}); }
    // Back end: `n` draws of the buffer are behind it.
    void Reached(uint32_t n) { reached_.store(n, std::memory_order_relaxed); }
    uint32_t Passed() const { return passed_; } // (after Finish)
    // Back end: no further image is wanted of this job (the worker is out of it by the time Finish is called, unless it is held up inside one draw).
    void Stop() { cancel_.store(true, std::memory_order_relaxed); }
    // Back end: draw i's image when it is ready (null: not ready, or none; *late tells which).
    const Image* Take(uint32_t i, bool* late) {
        if (i >= seen_) {
            seen_ = done_.load(std::memory_order_acquire);
            if (i >= seen_) { *late = true; return nullptr; }
        }
        *late = false;
        return &img_[i];
    }
    // Back end: true when the worker is out of the job (at most one draw later once it runs). `turn(k)` is called while waiting; false from it gives up.
    template <class Turn>
    bool Finish(Turn&& turn) {
        uint32_t want = kPosted;
        if (state_.compare_exchange_strong(want, kIdle, std::memory_order_acquire, std::memory_order_acquire)) return true; // (never started: taken back)
        cancel_.store(true, std::memory_order_relaxed);
        for (uint32_t k = 0; state_.load(std::memory_order_acquire) != kIdle; ++k)
            if (!turn(k)) return false;
        return true;
    }
    bool Idle() const { return state_.load(std::memory_order_acquire) == kIdle; } // (back end: the worker is out of the job it was left in)
    uint32_t Done() const { return done_.load(std::memory_order_acquire); }
    const PrepStats& WorkStats() const { return b_.st; } // (after Finish)
    uint32_t Used() const { return b_.Used(); }
private:
    const Table* t_ = nullptr;
    const DrawRec* d_ = nullptr;
    uint32_t n_ = 0, cap_ = 0, imgCap_ = 0, seen_ = 0;
    const float* u_ = nullptr;
    size_t un_ = 0;
    uint8_t* mem_ = nullptr;
    HalfFn half_ = nullptr;
    Image* img_ = nullptr;
    Builder b_;
    alignas(64) std::atomic<uint32_t> state_{kIdle};
    std::atomic<bool> cancel_{false};
    uint32_t passed_ = 0; // (the worker's; read after Finish)
    alignas(64) std::atomic<uint32_t> reached_{0};
    alignas(64) std::atomic<uint32_t> done_{0};
};
} // namespace vgx::beprep
