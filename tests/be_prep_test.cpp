// GXV_BE_PREP (platform/vgx/src/vgx_be_prep.h): the images made on the helper core are, byte for byte, what the draw's own blocks give; draws that cannot have one
// have none; the hand-over never shows an image before its bytes, and a job can be taken back at any time.
// Run with tools/test_vgx_be_prep.sh (plain, ThreadSanitizer, AddressSanitizer).
#include "vgx_be_prep.h"
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
using namespace vgx;
using namespace vgx::beprep;
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { if (++g_fail < 20) { std::printf("FAIL %s:%d %s: ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)
static void Half(uint16_t* d, const float* s, uint32_t rows) { for (uint32_t i = 0; i < rows * 4; ++i) { const _Float16 h = static_cast<_Float16>(s[i]); std::memcpy(d + i, &h, 2); } }
static std::mt19937 rng(12345);
static uint32_t R(uint32_t n) { return static_cast<uint32_t>(rng() % n); }

static void MakeRecipe(Recipe& r) {
    r.owner = R(1000); r.link = R(1000);
    static const uint8_t kBlock[7] = {UB_PROJ, UB_MV, UB_TEXM, UB_TEXM, UB_PAL, UB_LIGHT, UB_TEV};
    uint32_t at[2] = {0, 0};
    for (int us = 0; us < 7; ++us) {
        if (us && R(3) == 0) continue;
        Piece& p = r.pc[r.pieces++];
        p.us = static_cast<uint8_t>(us);
        p.block = kBlock[us];
        p.stage = us == 6;
        p.half = us == 6 && R(2);
        p.skip = us == 3 ? 24 : 0;
        p.n = static_cast<uint16_t>(us == 0 ? 4 : 1 + R(8));
        p.span = static_cast<uint16_t>(p.skip + p.n * 4);
        if (us >= 5 && R(2)) { // gathered rows
            uint8_t* rows = us == 5 ? r.rowsLt : r.rowsTev;
            uint32_t mx = 0;
            for (uint32_t i = 0; i < p.n; ++i) { rows[i] = static_cast<uint8_t>(R(16)); mx = std::max<uint32_t>(mx, rows[i]); }
            p.rows = rows;
            p.span = static_cast<uint16_t>((mx + 1) * 4);
        }
        at[p.stage] += 16 * R(2); // a gap: bytes no piece writes
        p.dst = static_cast<uint16_t>(at[p.stage]);
        at[p.stage] += p.n * (p.half ? 8u : 16u);
    }
    r.bytes[0] = at[0]; r.bytes[1] = at[1];
    r.Seal();
}
// The piece as the ordinary path would store it, written the plain way.
static void CheckImage(const Recipe& r, const DrawRec& d, const float* u, const Image& im, const char* what) {
    for (uint32_t s = 0; s < 2; ++s) { // (bytes of no piece: zeros)
        std::vector<uint8_t> covered(r.bytes[s]);
        for (uint32_t k = 0; k < r.pieces; ++k) if (r.pc[k].stage == s) std::memset(&covered[r.pc[k].dst], 1, r.pc[k].n * (r.pc[k].half ? 8u : 16u));
        for (uint32_t i = 0; i < r.bytes[s]; ++i) if (!covered[i]) CHECK(im.img[s][i] == 0, "%s: gap byte %u of stage %u", what, i, s);
    }
    for (uint32_t k = 0; k < r.pieces; ++k) {
        const Piece& p = r.pc[k];
        const float* b = u + d.ublock[p.block];
        for (uint32_t i = 0; i < p.n; ++i) {
            const float* row = p.rows ? b + p.rows[i] * 4 : b + p.skip + i * 4;
            const uint8_t* got = im.img[p.stage] + p.dst + i * (p.half ? 8 : 16);
            uint16_t h[4];
            if (p.half) Half(h, row, 1);
            CHECK(std::memcmp(got, p.half ? static_cast<const void*>(h) : row, p.half ? 8 : 16) == 0, "%s: piece %u row %u", what, k, i);
        }
    }
}
struct Scene { std::vector<DrawRec> draws; std::vector<float> uni; };
static Scene MakeScene(const Table& t, uint32_t n, bool odd) {
    Scene s;
    uint32_t lastOff[UB_COUNT];
    for (uint32_t& o : lastOff) o = kNoBlock;
    for (uint32_t i = 0; i < n; ++i) {
        DrawRec d;
        const bool again = i && R(3) == 0; // (the draw before once more, as a mesh in several pieces is: the same blocks, or the same bytes in new ones)
        const uint32_t key = again ? static_cast<uint32_t>(s.draws[i - 1].vsId) << 16 | s.draws[i - 1].fsId : t.At(R(t.Count())).key;
        d.vsId = static_cast<uint16_t>(key >> 16); d.fsId = static_cast<uint16_t>(key);
        d.idxCount = R(20) ? 3 : 0;
        if (odd && R(25) == 0) d.vsId = 60000; // no recipe
        for (int b = 0; b < UB_COUNT; ++b) {
            const uint32_t k = again ? R(8) == 0 ? 3 : R(2) : R(4);
            if (k == 0 && lastOff[b] != kNoBlock) { d.ublock[b] = lastOff[b]; continue; }               // the same block again
            const uint32_t off = static_cast<uint32_t>(s.uni.size());
            for (int w = 0; w < 96; ++w) s.uni.push_back(k == 1 && lastOff[b] != kNoBlock ? s.uni[lastOff[b] + w] : static_cast<float>(static_cast<int>(R(2001)) - 1000) / 64.0f); // k 1: equal bytes elsewhere
            d.ublock[b] = lastOff[b] = off;
        }
        if (odd && R(30) == 0) d.ublock[R(UB_COUNT)] = kNoBlock;
        s.draws.push_back(d);
    }
    if (odd && n > 10) s.draws[n / 2].ublock[UB_PROJ] = static_cast<uint32_t>(s.uni.size()) - 8; // runs over the end
    return s;
}
int main() {
    auto t = std::make_unique<Table>();
    for (uint32_t i = 0; i < 90; ++i) { Recipe* r = t->Put((1 + R(300)) << 16 | (1 + R(300))); if (!r->pieces) MakeRecipe(*r); }
    CHECK(t->Find(0x7FFF0001u) == -1, "a key that is not there");
    { // a full table refuses
        Table f;
        for (uint32_t i = 0; i < kMaxRecipes; ++i) CHECK(f.Put(i + 1) != nullptr, "%u", i);
        CHECK(f.Put(99999) == nullptr, "full");
        for (uint32_t i = 0; i < kMaxRecipes; ++i) CHECK(f.Find(i + 1) == static_cast<int>(i), "%u", i);
        f.Clear();
        CHECK(f.Find(5) == -1 && f.Put(5) != nullptr, "cleared");
    }
    std::vector<uint8_t> mem(4 << 20);
    { // one thread: every image right, every refusal explained, sharing only what is equal
        Builder b;
        uint32_t reused = 0, refused = 0;
        for (int round = 0; round < 60; ++round) {
            Scene s = MakeScene(*t, 1 + R(700), round & 1);
            const uint32_t cap = round % 7 == 6 ? 20000 : static_cast<uint32_t>(mem.size());
            std::memset(mem.data(), 0xCD, mem.size());
            b.Begin(*t, s.uni.data(), s.uni.size(), mem.data(), cap, Half);
            std::vector<Image> im(s.draws.size());
            for (size_t i = 0; i < s.draws.size(); ++i) { b.Hint(s.draws[i]); b.Build(s.draws[i], im[i]); }
            CHECK(b.Used() <= cap, "%u", b.Used());
            for (size_t i = 0; i < s.draws.size(); ++i) { // (all checked at the end: a later image must not have written over an earlier one)
                const DrawRec& d = s.draws[i];
                const int at = t->Find(static_cast<uint32_t>(d.vsId) << 16 | d.fsId);
                bool can = at >= 0;
                if (can) for (uint32_t k = 0; k < t->At(at).pieces; ++k) { const Piece& p = t->At(at).pc[k]; const uint32_t o = d.ublock[p.block]; if (o == kNoBlock || o + p.span > s.uni.size()) can = false; }
                if (im[i].recipe) { CHECK(can && im[i].recipe == static_cast<uint32_t>(at) + 1, "draw %zu", i); if (can) CheckImage(t->At(at), d, s.uni.data(), im[i], "one thread"); }
                else if ((im[i].why & 0xFF) == kPassed) CHECK(false, "nobody was passed");
                else { ++refused; CHECK(!can || (im[i].why & 0xFF) == kFull, "draw %zu refused, why %u", i, im[i].why); if ((im[i].why & 0xFF) == kMissing) CHECK((im[i].why >> 8) == static_cast<uint32_t>(at) + 1, "whose"); }
            }
            reused += b.st.reused;
        }
        CHECK(reused > 1000 && refused > 50, "the cases were met: reused %u refused %u", reused, refused);
    }
    { // a job taken back before the worker woke: nothing is made, and the late wake-up does nothing; the next job runs
        Job job;
        Scene s = MakeScene(*t, 50, false);
        std::memset(mem.data(), 0xCD, mem.size());
        const auto post = [&] { job.Post(*t, s.draws.data(), 50, s.uni.data(), s.uni.size(), mem.data(), static_cast<uint32_t>(mem.size()), Half); };
        const auto never = [](uint32_t) { return false; };
        bool late = false;
        post();
        CHECK(job.Finish(never), "taken back");
        job.Work();
        CHECK(job.Take(0, &late) == nullptr && late && job.Done() == 0, "nothing was made");
        bool clean = true;
        for (uint8_t b : mem) clean &= b == 0xCD;
        CHECK(clean, "nothing was written");
        post();
        job.Work();
        CHECK(job.Finish(never) && job.Done() == 50 && job.Take(49, &late) != nullptr && !late, "the next job");
    }
    { // a helper that starts late goes on ahead of the back end, and says so for the draws it left out
        Job job;
        Scene s = MakeScene(*t, 200, false);
        for (DrawRec& d : s.draws) d.idxCount = 3;
        job.Post(*t, s.draws.data(), 200, s.uni.data(), s.uni.size(), mem.data(), static_cast<uint32_t>(mem.size()), Half);
        job.Reached(50);
        job.Work();
        bool late = false;
        CHECK(job.Finish([](uint32_t) { return false; }) && job.Done() == 200 && job.Passed() == 50 + kLead, "passed %u", job.Passed());
        for (uint32_t i = 0; i < 200; ++i) {
            const Image* im = job.Take(i, &late);
            CHECK(im && (i < 50 + kLead ? !im->recipe && im->why == kPassed : im->recipe != 0), "draw %u", i);
            if (im && im->recipe) CheckImage(t->At(im->recipe - 1), s.draws[i], s.uni.data(), *im, "ahead");
        }
    }
    { // the hand-over: a real worker thread, the back end reading as it goes, jobs taken back early
        Job job;
        std::mutex mu; std::condition_variable cv; int wake = 0; bool quit = false; unsigned ticks = 0;
        std::thread w([&] { for (;;) { { std::unique_lock<std::mutex> l(mu); cv.wait(l, [&] { return wake > 0 || quit; }); if (quit) return; --wake; } job.Work([&] { if (++ticks % 7 == 0) std::this_thread::sleep_for(std::chrono::microseconds(100)); }); } }); // (the tick naps now and then, as the fourth core's rule makes it)
        uint64_t used = 0, late = 0, back = 0, passed = 0;
        for (int round = 0; round < 400; ++round) {
            Scene s = MakeScene(*t, 1 + R(500), round & 1);
            job.Post(*t, s.draws.data(), static_cast<uint32_t>(s.draws.size()), s.uni.data(), s.uni.size(), mem.data(), static_cast<uint32_t>(mem.size()), Half);
            { std::lock_guard<std::mutex> l(mu); ++wake; } cv.notify_one();
            if (round % 3 == 0) std::this_thread::sleep_for(std::chrono::microseconds(R(400)));
            const uint32_t stop = round % 5 == 4 ? R(static_cast<uint32_t>(s.draws.size())) : static_cast<uint32_t>(s.draws.size());
            const uint32_t letGo = round % 4 == 1 ? stop * 3 / 4 : ~0u; // (the back end lets a late helper go before the end)
            for (uint32_t i = 0; i < stop; ++i) {
                if (i == letGo) job.Stop();
                if (round % 3 == 2 && i % 16 == 0) job.Reached(i); // (the helper is told where the back end is)
                bool isLate = false;
                const Image* im = job.Take(i, &isLate);
                if (!im) { CHECK(isLate, "not late"); ++late; if (R(4) == 0) std::this_thread::yield(); continue; }
                if (im->recipe) { ++used; CheckImage(t->At(im->recipe - 1), s.draws[i], s.uni.data(), *im, "threads"); }
            }
            const bool done = job.Finish([](uint32_t) { std::this_thread::yield(); return true; });
            CHECK(done, "finish");
            passed += job.Passed();
            back += job.Done() < s.draws.size();
            std::memset(mem.data(), 0xEE, 1 << 20); // (nobody may still be writing: thread sanitizer and the next round would see it)
        }
        { std::lock_guard<std::mutex> l(mu); quit = true; } cv.notify_one();
        w.join();
        CHECK(ticks > 0, "the tick was called");
        CHECK(used > 0, "used %llu", (unsigned long long)used); // (how many jobs are cut short depends on the machine: printed only)
        std::printf("be_prep_test: threads: %llu images used, %llu draws not ready, %llu jobs taken back, %llu draws passed over\n", (unsigned long long)used, (unsigned long long)late, (unsigned long long)back, (unsigned long long)passed);
    }
    std::printf(g_fail ? "be_prep_test: %d FAILED\n" : "be_prep_test: ok\n", g_fail);
    return g_fail != 0;
}
