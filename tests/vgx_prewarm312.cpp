// prewarm312 (GXV_PREWARM312): the display-list cache with a list built ahead of its first draw (vgx_dlcache.cpp DlPrewarm312List) against the same list built at its draws.
// One scenario a process (the cache is the process's); tools/test_prewarm312.sh runs them and compares their lines. What a run prints:
//   buffers=   the static buffers the back end was handed, in order: their vertex bytes and indices (what Promote made)
//   steady=    pictures 4-6: every draw's state and its triangles' vertex bytes, resolved through the arena or the static buffer it draws from
//   first=     the first picture in play, the same way (in a prewarmed run it must already be the steady picture)
//   counters   built / promoted / already / built in play / verify checked / verify differing, lists in the cache at the end
#include "vgx_state.h"
#include "vgx_fesplit.h"
#include "vgx_guestmem.h"
#include "vgx_hle.h"
#include "port/prewarm312.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C" int64_t port_host_time_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int64_t port_thread_cpu_us() { return port_host_time_ns() / 1000; }
extern "C" void port_vgx2_boost(int) {}
extern "C" void port_log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
}
// The game's hooks the stage tally reads: a stage key, and whether its screen is open.
static uint32_t sStage = 0x4aa29ec8u;
static int sQuiet = 0;
extern "C" uint32_t port_scene_key(void) { return sStage; }
extern "C" uint32_t port_scene_loading_key(void) { return 0; }
extern "C" int port_scene_loading_active(void) { return 0; }
extern "C" int port_screen_quiet(void) { return sQuiet; }

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

namespace {
using namespace vgx;
namespace pw = port::prewarm312;
alignas(4096) uint8_t ram[2 * 1024 * 1024];
constexpr uint32_t kGuestBase = 0x80000000u;
struct Buf { std::vector<uint8_t> vtx; std::vector<uint16_t> idx; };
std::map<uint32_t, Buf> bufs;
unsigned pictures = 0, playPicture = 0, staticDraws = 0, arenaDraws = 0, uploads = 0;
bool firstAllStatic = false;
uint64_t buffersDigest = 14695981039346656037ull, steadyDigest = 14695981039346656037ull, firstDigest = 14695981039346656037ull;
void Check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "CHECK FAILED: %s\n", what); std::abort(); }
}
#define CHECK(x) Check((x), #x)
void Hash(uint64_t& d, const void* p, size_t n) {
    const auto* bytes = static_cast<const uint8_t*>(p);
    while (n--) d = (d ^ *bytes++) * 1099511628211ull;
}
bool sCount = false; // pictures drawn "in play" are numbered and hashed
void Observe(CmdBuf& b) {
    ++pictures;
    uint64_t d = 14695981039346656037ull;
    unsigned st = 0, ar = 0;
    for (const auto& cmd : b.cmds) {
        if (cmd.type == CMD_BUF_UPLOAD) {
            const BufUpload& u = b.bufUploads.at(cmd.arg);
            Buf& dst = bufs[u.bufId];
            dst.vtx.assign(u.vtx.begin(), u.vtx.end());
            dst.idx = u.idx;
            ++uploads;
            const uint32_t sizes[2] = {static_cast<uint32_t>(dst.vtx.size()), static_cast<uint32_t>(dst.idx.size())};
            Hash(buffersDigest, sizes, sizeof sizes);
            Hash(buffersDigest, dst.vtx.data(), dst.vtx.size());
            Hash(buffersDigest, dst.idx.data(), dst.idx.size() * 2);
            continue;
        }
        if (cmd.type != CMD_DRAW) continue;
        const auto& dr = b.draws.at(cmd.arg);
        const auto layout = MakeLayout(dr.layoutMask);
        Hash(d, &dr.prim, sizeof dr.prim);
        Hash(d, &dr.rs, sizeof dr.rs);
        Hash(d, &dr.layoutMask, sizeof dr.layoutMask);
        Hash(d, &dr.idxCount, sizeof dr.idxCount);
        const uint8_t isStatic = dr.vbuf ? 1 : 0;
        Hash(d, &isStatic, 1);
        if (dr.vbuf) {
            ++st;
            const auto f = bufs.find(dr.vbuf);
            CHECK(f != bufs.end());
            const Buf& sb = f->second;
            for (uint32_t i = 0; i < dr.idxCount; ++i) {
                const size_t p = dr.vtxOffset + size_t(sb.idx.at(dr.idxOffset + i)) * layout.stride;
                CHECK(p + layout.stride <= sb.vtx.size());
                Hash(d, sb.vtx.data() + p, layout.stride);
            }
        } else {
            ++ar;
            const size_t base = (b.vtxChunks.empty() ? 0 : b.vtxChunks.at(dr.vchunk)) + dr.vtxOffset;
            for (uint32_t i = 0; i < dr.idxCount; ++i) {
                const size_t p = base + size_t(b.idx.at(dr.idxOffset + i)) * layout.stride;
                CHECK(p + layout.stride <= b.vtx.size());
                Hash(d, b.vtx.data() + p, layout.stride);
            }
        }
    }
    if (sCount) {
        ++playPicture;
        staticDraws += st;
        arenaDraws += ar;
        if (playPicture == 1) { firstDigest = d; firstAllStatic = st != 0 && ar == 0; }
        if (playPicture >= 4 && playPicture <= 6) Hash(steadyDigest, &d, sizeof d);
    }
    backend::Execute(b);
}
const uint8_t* Resolve(uint32_t addr, uint32_t* bytesToEnd) {
    if (addr < kGuestBase || addr >= kGuestBase + sizeof ram) return nullptr;
    *bytesToEnd = static_cast<uint32_t>(kGuestBase + sizeof ram - addr);
    return ram + (addr - kGuestBase);
}
struct Mesh { uint8_t* list; uint32_t size; uint8_t *pos, *nrm, *col, *uv; unsigned verts; };
// A list of `n` triangle strips of 3-9 (some 32) vertices, indexed position / normal / colour / texture coordinate, as J3D's static shapes are.
Mesh MakeMesh(uint8_t* at, unsigned n, unsigned seed) {
    Mesh m{};
    m.list = at;
    m.pos = at + 96 * 1024;
    m.nrm = m.pos + 96 * 1024;
    m.col = m.nrm + 96 * 1024;
    m.uv = m.col + 64 * 1024;
    unsigned size = 0, v = 0;
    for (unsigned s = 0; s < n; ++s) {
        const unsigned count = s % 29 == 0 ? 32 : 3 + ((s * 113u + (s >> 3) + seed) % 7u);
        at[size++] = 0x98;
        at[size++] = 0;
        at[size++] = static_cast<uint8_t>(count);
        for (unsigned i = 0; i < count; ++i, ++v) {
            for (unsigned a = 0; a < 4; ++a) {
                at[size++] = static_cast<uint8_t>(v >> 8);
                at[size++] = static_cast<uint8_t>(v);
            }
            const int16_t p[] = {int16_t(int(i % 7) - 3 + int(seed)), int16_t(int(v % 5) - 2), -2};
            const int16_t normal[] = {0, 0, 16384};
            const int16_t tex[] = {int16_t(v + seed), int16_t(v * 3)};
            const uint32_t rgba = (v * 131u + seed) | 0xff000000u;
            std::memcpy(m.pos + 6 * v, p, sizeof p);
            std::memcpy(m.nrm + 6 * v, normal, sizeof normal);
            std::memcpy(m.col + 4 * v, &rgba, 4);
            std::memcpy(m.uv + 4 * v, tex, sizeof tex);
        }
    }
    while (size & 31) at[size++] = 0;
    CHECK(size < 96 * 1024 && v < 16000);
    m.size = size;
    m.verts = v;
    return m;
}
void Bind(const Mesh& m, const uint8_t* colourAt = nullptr) {
    g.arrays[9] = {m.pos, 6 * m.verts, 6, true};
    g.arrays[10] = {m.nrm, 6 * m.verts, 6, true};
    g.arrays[11] = {colourAt ? colourAt : m.col, 4 * m.verts, 4, true};
    g.arrays[13] = {m.uv, 4 * m.verts, 4, true};
}
uint32_t GuestAddr(const uint8_t* p) { return kGuestBase + static_cast<uint32_t>(p - ram); }
// The four markers that name a list, as the game's walk writes them.
void Name(const Mesh& m) {
    uint32_t w[4];
    pw::Encode(GuestAddr(m.list), m.size, w);
    for (uint32_t x : w) WriteBP(0xFF000000u | x);
}
void Play(const Mesh* a, const Mesh* b, unsigned n) {
    sQuiet = 0;
    sCount = true;
    for (unsigned i = 0; i < n; ++i) {
        if (a) { Bind(*a); CallList(a->list, a->size); }
        if (b) { Bind(*b); CallList(b->list, b->size); }
        FrontPresent(true, nullptr);
    }
    sCount = false;
}
size_t Lists() { size_t l = 0, byp = 0; DlCacheListCounts(l, byp); return l; }
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string sc = argv[1];
    const Mesh A = MakeMesh(ram, 700, 0), B = MakeMesh(ram + 512 * 1024, 300, 5);
    uint8_t* const otherCol = ram + 1536 * 1024; // a second copy of A's colours at another address (another vertex state, the same bytes)
    std::memcpy(otherCol, A.col, 4 * A.verts);
    hle::RegisterGuestRam(ram, sizeof ram);
    GuestHooks hooks;
    hooks.resolve = &Resolve;
    SetGuestHooks(hooks);
    SetFrameSink(Observe);
    ResetState();
    split::FrameBegin();
    g.cpArrayStale = 0;
    for (int attr : {9, 10, 11, 13}) SetVcd(attr, 3);
    SetVat(0, 9, 1, 3, 2); SetVat(0, 10, 0, 3, 14); SetVat(0, 11, 1, 5, 0); SetVat(0, 13, 1, 3, 9);
    g.efbW = 640; g.efbH = 480;
    WriteBP(0x59000000 | (171u << 10) | 171u);
    WriteBP(0x20000000 | (342u << 12) | 342u);
    WriteBP(0x21000000 | (981u << 12) | 821u);
    WriteBP(0x40000000 | 0x17u);
    WriteBP(0x41000000 | 8u);
    WriteBP(0x43000000);
    const int mode = Prewarm312Mode();
    const bool mutate = sc == "lazy-mut" || sc == "stale" || sc == "verify-neg";
    uint64_t c[12] = {};
    // ---- behind the closed screen
    sQuiet = 2;
    if (sc == "prewarm" || sc == "verify" || sc == "verify-neg" || sc == "stale" || sc == "cap" || sc == "hold" || sc == "wrongkey" || sc == "direct") {
        CHECK(mode != 0);
        Bind(B); // (what the registers hold before the scope: must be what they hold after it)
        const State before = g;
        WarmScopeMarker(14);
        CHECK(WarmScopeActive());
        if (sc == "direct") {
            // (the function itself, without the markers)
            Bind(A);
            CHECK(DlPrewarm312List(A.list, A.size) == pw::kBuilt);
            CHECK(DlPrewarm312List(A.list, A.size) == pw::kAlready);
            Bind(B);
            CHECK(DlPrewarm312List(B.list, B.size) == pw::kBuilt);
            CHECK(DlPrewarm312List(ram + 1800 * 1024, 16) == pw::kTiny);
            static uint8_t outside[256];
            CHECK(DlPrewarm312List(outside, sizeof outside) == pw::kNotGuest);
        } else {
            Bind(A, sc == "wrongkey" ? otherCol : nullptr);
            Name(A);
            if (sc != "hold") Name(A); // (named twice: the second finds it)
            Bind(B);
            Name(B);
        }
        WarmScopeMarker(15);
        CHECK(!WarmScopeActive());
        CHECK(std::memcmp(g.vcd, before.vcd, sizeof g.vcd) == 0 && std::memcmp(g.vat, before.vat, sizeof g.vat) == 0);
        for (int a = 9; a <= 20; ++a) CHECK(g.arrays[a].data == before.arrays[a].data && g.arrays[a].stride == before.arrays[a].stride);
        FrontPresent(true, nullptr); // (the closed picture: the static buffers' uploads go with it)
        DlPrewarm312Counters(c);
        if (sc == "cap") { CHECK(c[0] == 1 && c[1] == 1); }
        else { CHECK(c[0] == 2 && c[1] == 2 && c[3] == 0); CHECK(c[2] == (sc == "hold" ? 0u : 1u)); }
        CHECK(c[6] > 0);
        CHECK(Lists() == (sc == "cap" ? 1u : 2u));
        CHECK(uploads == (sc == "cap" ? 1u : 2u)); // (nothing was drawn, and the buffers are with the back end already)
    } else if (sc == "outside") {
        // named outside a scope: nothing is built
        CHECK(mode != 0);
        Bind(A);
        Name(A);
        FrontPresent(true, nullptr);
        DlPrewarm312Counters(c);
        CHECK(c[0] == 0 && Lists() == 0 && uploads == 0);
    } else {
        FrontPresent(true, nullptr); // (the same closed picture, with nothing in it)
    }
    if (mutate) {
        // the game changes a colour of A between the load and the first draw: with a write notification ("stale", "lazy-mut"), or behind the cache's back ("verify-neg")
        A.col[41] ^= 0x5A;
        if (sc != "verify-neg") hle::NotifyGuestWrite(A.col + 40, 4);
    }
    // ---- in play
    if (sc == "man-learn" || sc == "man-use") {
        // The stage manifest (GXV_PREWARM312_FILE names its file; GXV_PREWARM312_DL_KIB=400: A's entry is over half of it, both lists fit).
        //   man-learn  nothing is named; play draws A only; the stage is left: the file names A
        //   man-use    A and B are named: A is in the manifest (taken), B is not and the unlisted lists' half of the cap is used up (left for its draw); play draws both: B is
        //              built at its draw and joins the manifest; a second run of man-use then finds both named and prewarms both.
        CHECK(mode == 1);
        if (sc == "man-use") {
            sQuiet = 2;
            WarmScopeMarker(14);
            Bind(A);
            Name(A);
            Bind(B);
            Name(B);
            WarmScopeMarker(15);
            FrontPresent(true, nullptr);
            DlPrewarm312Counters(c);
            std::printf("man-use: known %llu prewarmed %llu in-manifest %llu not-listed %llu\n", (unsigned long long)c[11], (unsigned long long)c[0], (unsigned long long)c[9],
                        (unsigned long long)c[8]);
        }
        Play(&A, sc == "man-use" ? &B : nullptr, 8);
        DlPrewarm312Counters(c);
        std::printf("%s: built in play %llu, added to the manifest %llu\n", sc.c_str(), (unsigned long long)c[3], (unsigned long long)c[10]);
        sStage = 0x11112222u; // the stage is left: its manifest is written
        sQuiet = 2;
        FrontPresent(true, nullptr);
        return 0;
    }
    if (sc == "hold") {
        // B is never drawn: 1500 pictures of A (the age that lets a list go is 600, a sweep every 120)
        Play(&A, nullptr, 1500);
        CHECK(Lists() == 2);          // (held)
        sStage = 0x11112222u;         // the stage is left
        Play(&A, nullptr, 1500);
        CHECK(Lists() == 1);          // (aged out like any other entry)
        DlPrewarm312Counters(c);
        std::printf("hold: kept 1500 pictures, let go after the stage\n");
        return 0;
    }
    if (sc == "nohold") {
        // the control: with the switch off an entry not drawn for 600 pictures goes
        Play(&A, &B, 2);
        CHECK(Lists() == 2);
        Play(&A, nullptr, 1500);
        CHECK(Lists() == 1);
        std::printf("nohold: let go\n");
        return 0;
    }
    Play(&A, &B, 8);
    DlPrewarm312Counters(c);
    CHECK(playPicture == 8 && staticDraws != 0);
    if (mode == 2) { // (the verify line is said once its count has stood for 120 pictures)
        const unsigned st = staticDraws, ar = arenaDraws;
        Play(&A, &B, 130);
        staticDraws = st;
        arenaDraws = ar;
    }
    CHECK(Lists() == (sc == "wrongkey" ? 2u : 2u));
    if (sc == "prewarm" || sc == "direct") CHECK(c[3] == 0 && firstAllStatic && arenaDraws == 0);  // nothing built in play; the first picture is the steady one
    if (sc == "lazy1") CHECK(c[3] == 2 && !firstAllStatic);                                          // the census counts what play builds
    if (sc == "verify") CHECK(c[4] == 2 && c[5] == 0 && c[3] == 2);                                  // both checked, none differs; the lazy work was done
    if (sc == "verify-neg") CHECK(c[4] == 2 && c[5] == 1);                                           // the comparison sees a changed source
    if (sc == "stale") CHECK(c[3] == 1 && arenaDraws != 0);                                          // A was built again at its draw, B was a hit
    if (sc == "cap") CHECK(c[3] == 1);                                                               // the list over the cap is built at its draw
    if (sc == "wrongkey") CHECK(c[3] == 1);                                                          // A's key was not the draw's: built at its draw, B a hit
    if (sc == "outside") CHECK(c[3] == 2);
    // every scenario ends with the same two static buffers drawn; "buffers" is printed in upload order, which the wrong key and the stale case change
    std::printf("steady=%016llx first=%016llx first_static=%d uploads=%u\n", static_cast<unsigned long long>(steadyDigest), static_cast<unsigned long long>(firstDigest),
                firstAllStatic ? 1 : 0, uploads);
    std::printf("buffers=%016llx\n", static_cast<unsigned long long>(buffersDigest));
    std::fprintf(stderr, "%s: mode %d: built %llu promoted %llu already %llu built-in-play %llu verify-checked %llu verify-differing %llu; draws static %u arena %u\n", sc.c_str(), mode,
                 (unsigned long long)c[0], (unsigned long long)c[1], (unsigned long long)c[2], (unsigned long long)c[3], (unsigned long long)c[4], (unsigned long long)c[5],
                 staticDraws, arenaDraws);
    return 0;
}
