// bash tools/test_ocean_mesh.sh
// GXV_OCEAN_MESH / GXV_OCEAN_VIS (port/ocean_mesh.h), the game's side: the grid packet against the 24 strips of the original
// path (port/ocean_pack.h Strips<>::Write, itself checked against the GX writers by tests/ocean_pack.cpp), the fallbacks, the
// shared snapshot, and the cut against an oracle in double precision.
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
#include <revolution/gx/GXVert.h>
#include "port/ocean_pack.h"
#include "port/ocean_mesh.h"
#include "../platform/vgx/src/vgx_ocean_grid.h"

static std::vector<uint8_t> fifo(64 << 10);
uint8_t* __PortGXFifoPtr;
uint8_t* __PortGXFifoLimit;
static unsigned overflows;
static bool bufferEnd; // (the staging buffer's end: a publish makes no room)
void __PortGXFifoOverflow() {
    ++overflows;
    if (!bufferEnd) __PortGXFifoLimit = fifo.data() + fifo.size();
}
static int replayOk = 1;
extern "C" int __PortGXReplayOk(void) { return replayOk; }
void port_log_summary(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

struct Point {
    struct { float x, y, z; } mVertexPosition;
    uint8_t mAlpha;
};
struct Bowl {
    Point points[625];
    Point* order[625];
    float* mVtxTex0Array;
    float* mVtxTex1Array;
    float* mVtxTex2Array;
    float* mVtxTex3Array;
    std::vector<float> uv[4];
    mutable unsigned reads = 0;
    const Point* getPoint(int x, int y) const {
        ++reads;
        return order[x * 25 + y];
    }
    // OceanBowl::initPoints' arrays (the same expressions).
    Bowl() {
        const float rate[4] = {0.05f, 0.05f, 0.1f, 5.0f / 120.0f};
        for (int m = 0; m < 4; ++m) {
            uv[m].resize(24 * 25 * 4);
            int index = 0;
            float hi = rate[m], lo = 0.0f;
            for (int x = 0; x < 24; ++x) {
                float t = 0.0f;
                for (int y = 0; y < 25; ++y) {
                    uv[m][index + 0] = hi;
                    uv[m][index + 1] = t;
                    uv[m][index + 2] = lo;
                    uv[m][index + 3] = t;
                    t += rate[m];
                    index += 4;
                }
                lo = hi;
                hi += rate[m];
            }
        }
        mVtxTex0Array = uv[0].data();
        mVtxTex1Array = uv[1].data();
        mVtxTex2Array = uv[2].data();
        mVtxTex3Array = uv[3].data();
        for (int i = 0; i < 625; ++i) order[i] = &points[i];
    }
};

static std::mt19937 rng(20261212);
static float Rand(float lo, float hi) { return lo + (hi - lo) * (rng() >> 8) / 16777216.0f; }

// The bowl as the game lays it out: 200 units between points, waves up to 70 high, alpha from the wave scale; the pointer grid shuffled
// (the game rotates its rows and columns as the player moves).
static void Shape(Bowl& b, bool shuffle) {
    std::vector<int> slot(625);
    for (int i = 0; i < 625; ++i) slot[i] = i;
    if (shuffle) std::shuffle(slot.begin(), slot.end(), rng);
    for (int c = 0; c < 25; ++c) {
        for (int y = 0; y < 25; ++y) {
            Point& p = b.points[slot[c * 25 + y]];
            b.order[c * 25 + y] = &p;
            p.mVertexPosition.x = (y - 12) * 200.0f + 13.0f;
            p.mVertexPosition.y = Rand(-70.0f, 70.0f);
            p.mVertexPosition.z = (c - 12) * 200.0f - 7.0f;
            p.mAlpha = static_cast<uint8_t>(rng() % 5 == 0 ? 0 : rng());
        }
    }
}

static uint32_t Be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }

struct Packet {
    bool sent = false;
    unsigned count = 0;
    std::vector<uint8_t> bytes;
};

struct Camera {
    float view[3][4];
    float proj[7], vp[6];
    uint32_t scis[4];
};
static Camera camera;
static bool starve; // (the state GXBegin sends takes the packet's room: the element-wise writers)

template <bool Bloom>
static Packet Submit(const Bowl& bowl) {
    Packet out;
    std::fill(fifo.begin(), fifo.end(), 0xa5);
    __PortGXFifoPtr = fifo.data() + 5;
    __PortGXFifoLimit = fifo.data() + fifo.size();
    const uint8_t* start = nullptr;
    out.sent = port::ocean::Mesh<Bloom>::SubmitWith(
        bowl, camera.view,
        [&](unsigned n) {
            out.count = n;
            start = __PortGXFifoPtr;
            if (starve) __PortGXFifoLimit = __PortGXFifoPtr + 100;
        },
        [](const port::ocean::MeshPoint& p, uint32_t index) {
            GXPosition3f32(p.x, p.y, p.z);
            GXColor4u8(255, 255, 255, static_cast<u8>(p.color));
            GXTexCoord2s16(static_cast<s16>(index), static_cast<s16>(index));
            if (!Bloom) GXTexCoord2s16(static_cast<s16>(index), static_cast<s16>(index));
        },
        [] {},
        [](port::ptclcull::ClipNow& clip) { return port::ptclcull::ClipFromGx(clip, camera.proj, camera.vp, camera.scis); });
    if (out.sent) out.bytes.assign(start, static_cast<const uint8_t*>(__PortGXFifoPtr));
    else CHECK(__PortGXFifoPtr == fifo.data() + 5); // (nothing written: the caller's strips follow the material directly)
    return out;
}

// The packet against the original strips: every vertex of every strip the grid stands for has the position and colour bytes of the
// original strip's vertex and names UV entries with the same numbers. Returns the grid's range.
template <bool Bloom>
static port::ocean::MeshRange Compare(const Bowl& bowl, const Packet& pk) {
    using Strips = port::ocean::Strips<Bloom>;
    constexpr unsigned step = Bloom ? 20 : 24, maps = Bloom ? 2 : 4;
    CHECK(pk.bytes.size() == pk.count * step);
    uint32_t base = 0;
    const unsigned side = vgx::oceangrid::MeshSide(pk.bytes.data(), pk.count, step, maps, &base);
    CHECK(side >= 2 && pk.count % side == 0);
    const unsigned cols = pk.count / side;
    port::ocean::MeshRange r;
    r.c0 = base / 50;
    r.y0 = (base % 50) / 2;
    CHECK(base % 2 == 0);
    r.c1 = r.c0 + cols - 1;
    r.y1 = r.y0 + side - 1;
    CHECK(r.c1 <= 24 && r.y1 <= 24);
    const float* arrays[4] = {bowl.mVtxTex0Array, bowl.mVtxTex1Array, bowl.mVtxTex2Array, bowl.mVtxTex3Array};
    uint8_t original[Strips::kBytes];
    for (unsigned row = r.c0; row < r.c1; ++row) {
        CHECK(Strips::Write(original, bowl, row, 0, 50) == original + Strips::kBytes);
        for (unsigned i = 2 * r.y0; i < 2 * r.y1 + 2; ++i) { // the strip's vertices of the points kept
            const unsigned k = row - r.c0 + ((i & 1) ? 0 : 1), j = i / 2 - r.y0;
            const uint8_t* mine = pk.bytes.data() + (k * side + j) * step;
            const uint8_t* theirs = original + i * step;
            CHECK(!std::memcmp(mine, theirs, 16));
            const uint32_t a = Be32(mine + 16) >> 16, b = Be32(theirs + 16) >> 16;
            CHECK(b == row * 50 + i && a < 1200);
            for (unsigned m = 0; m < maps; ++m) CHECK(!std::memcmp(arrays[m] + a * 2, arrays[m] + b * 2, 8));
        }
    }
    return r;
}

// Whether no pixel can come from the triangle: all three points in one half-space the clip volume lies outside of (the test's planes,
// in double precision, without its error margins).
static bool Hidden(const Bowl& bowl, const int tri[3][2], const port::ptclcull::ClipNow& clip) {
    unsigned all = 31;
    for (int v = 0; v < 3; ++v) {
        const Point& p = *bowl.order[tri[v][0] * 25 + tri[v][1]];
        const double x = p.mVertexPosition.x, y = p.mVertexPosition.y, z = p.mVertexPosition.z;
        double e[3];
        for (int r = 0; r < 3; ++r)
            e[r] = double(camera.view[r][0]) * x + double(camera.view[r][1]) * y + double(camera.view[r][2]) * z + double(camera.view[r][3]);
        const double cx = double(clip.p[0]) * e[0] + double(clip.p[1]) * e[2], cy = double(clip.p[2]) * e[1] + double(clip.p[3]) * e[2], cw = -e[2];
        unsigned m = 0;
        if (clip.sides) {
            if (cx - double(clip.kx) * cw > 0) m |= 1;
            if (-cx - double(clip.kx) * cw > 0) m |= 2;
            if (cy - double(clip.ky) * cw > 0) m |= 4;
            if (-cy - double(clip.ky) * cw > 0) m |= 8;
        }
        if (-cw > 0) m |= 16;
        all &= m;
    }
    return all != 0;
}

static void RandomCamera(unsigned i) {
    // A camera near the bowl looking somewhere: rotation about Y and X, then a translation.
    const float yaw = Rand(-3.14159f, 3.14159f), pitch = i % 7 == 0 ? Rand(-1.5f, 1.5f) : Rand(-0.6f, 0.3f);
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const float rot[3][3] = {{cy, 0, -sy}, {sy * sp, cp, cy * sp}, {sy * cp, -sp, cy * cp}};
    const float eye[3] = {Rand(-2600, 2600), i % 5 == 0 ? Rand(-900, -50) : Rand(50, 1500), Rand(-2600, 2600)};
    for (int r = 0; r < 3; ++r) {
        for (int k = 0; k < 3; ++k) camera.view[r][k] = rot[r][k];
        camera.view[r][3] = -(rot[r][0] * eye[0] + rot[r][1] * eye[1] + rot[r][2] * eye[2]);
    }
    // GX perspective: p0 = cot / aspect, p1 = 0, p2 = cot, p3 = 0, then the depth pair.
    const float cot = 1.0f / std::tan(Rand(0.3f, 0.6f));
    camera.proj[0] = 0;
    camera.proj[1] = cot / 1.78f;
    camera.proj[2] = i % 9 == 0 ? Rand(-0.1f, 0.1f) : 0.0f;
    camera.proj[3] = cot;
    camera.proj[4] = 0;
    camera.proj[5] = -0.01f;
    camera.proj[6] = -10.0f;
    const bool half = i % 4 == 1; // (a capture pass: a smaller viewport and scissor)
    camera.vp[0] = 0; camera.vp[1] = 0; camera.vp[2] = half ? 320 : 640; camera.vp[3] = half ? 228 : 456; camera.vp[4] = 0; camera.vp[5] = 1;
    camera.scis[0] = 0; camera.scis[1] = 0; camera.scis[2] = half ? 320 : 640; camera.scis[3] = i % 13 == 0 ? 600 : (half ? 228 : 456);
}

int main() {
    __PortGXFifoBatch = 1;
    const int mode = port::ocean::MeshMode(), vis = port::ocean::VisMode();
    const unsigned minSide = port::ocean::MeshMinSide();
    Bowl bowl;
    Shape(bowl, true);
    RandomCamera(1);

    if (mode != 1) {
        // Off, or the checking mode: the strips, nothing written; mode 2 compares the seams.
        CHECK(!Submit<false>(bowl).sent && !Submit<true>(bowl).sent);
        const auto& st = port::ocean::gMeshStats<false>;
        CHECK(mode == 2 ? (st.seamChecks == 1 && st.seamDiffer == 0 && st.strips == 1) : st.passes == 0);
        if (mode == 2) {
            bowl.uv[2][(3 * 50 + 2 * 7) * 2] += 0.25f;
            CHECK(!Submit<false>(bowl).sent && st.seamDiffer == 1);
        }
        std::printf("PASS mode %d: strips only\n", mode);
        return 0;
    }

    // 1. The whole grid, both passes, the points copied once for the two; then every refusal.
    unsigned grids = 0;
    for (unsigned i = 0; i < 200; ++i) {
        Shape(bowl, i % 2 == 0);
        port::ocean::MeshInvalidate(&bowl);
        RandomCamera(i);
        bowl.reads = 0;
        const Packet surface = Submit<false>(bowl);
        if (!surface.sent) { // (the cut found nothing that may be seen: the strips)
            CHECK(vis == 1);
            continue;
        }
        CHECK(bowl.reads == 625);
        const Packet bloom = Submit<true>(bowl);
        CHECK(bloom.sent && bowl.reads == 625); // (the surface pass's copy)
        const auto rs = Compare<false>(bowl, surface);
        const auto rb = Compare<true>(bowl, bloom);
        CHECK(rs.cols() == rb.cols() && rs.side() == rb.side());
        if (vis != 1) CHECK(surface.count == 625 && bloom.count == 625);
        CHECK(rs.side() >= minSide && rs.cols() >= 2);
        // The same bytes through the element-wise writers.
        starve = true;
        const Packet slow = Submit<false>(bowl);
        starve = false;
        CHECK(slow.sent && slow.count == surface.count && slow.bytes == surface.bytes && overflows);
        ++grids;
    }
    {
        const auto before = port::ocean::gMeshStats<false>;
        replayOk = 0;
        CHECK(!Submit<false>(bowl).sent);
        replayOk = 1;
        __PortGXFx = 1;
        CHECK(!Submit<false>(bowl).sent);
        __PortGXFx = 0;
        port::lockstep::gTurn = 1;
        CHECK(!Submit<false>(bowl).sent);
        port::lockstep::gTurn = 0;
        CHECK(Submit<false>(bowl).sent);
        // No room before the next publish step: the step is asked for, then the grid; at the buffer's end: the strips.
        for (int end = 0; end < 2; ++end) {
            std::fill(fifo.begin(), fifo.end(), 0xa5);
            __PortGXFifoPtr = fifo.data() + 5;
            __PortGXFifoLimit = __PortGXFifoPtr + 9000;
            bufferEnd = end != 0;
            const unsigned was = overflows;
            bool begun = false;
            const bool sent = port::ocean::Mesh<false>::SubmitWith(
                bowl, camera.view, [&](unsigned) { begun = true; }, [](const port::ocean::MeshPoint&, uint32_t) {}, [] {},
                [](port::ptclcull::ClipNow&) { return false; });
            CHECK(overflows == was + 1 && sent == !end && begun == !end);
            if (end) CHECK(__PortGXFifoPtr == fifo.data() + 5);
            bufferEnd = false;
        }
        const auto after = port::ocean::gMeshStats<false>;
        CHECK(after.strips == before.strips + 4 && after.noRoom == before.noRoom + 1 && after.published == before.published + 2 && after.seamDiffer == 0);
        // A new bowl whose seams differ: never a grid.
        Bowl other;
        Shape(other, false);
        other.uv[1][(9 * 50 + 2 * 3 + 1) * 2 + 1] += 1.0f;
        CHECK(!Submit<false>(other).sent && port::ocean::gMeshStats<false>.seamDiffer == 1);
        CHECK(Submit<false>(bowl).sent);
    }

    // 2. The cut: every triangle left out is hidden by the oracle; count what it saves.
    unsigned cutPasses = 0, hiddenPasses = 0, sentPoints = 0, leftOut = 0, oracleHidden = 0, total = 0;
    const unsigned poses = 4000;
    for (unsigned i = 0; i < poses; ++i) {
        if (i % 50 == 0) Shape(bowl, false);
        port::ocean::MeshInvalidate(&bowl);
        RandomCamera(i);
        port::ptclcull::ClipNow clip;
        CHECK(port::ptclcull::ClipFromGx(clip, camera.proj, camera.vp, camera.scis));
        const Packet pk = Submit<false>(bowl);
        port::ocean::MeshRange r;
        if (pk.sent) r = Compare<false>(bowl, pk);
        else ++hiddenPasses; // (nothing may be seen: the caller's strips, all of them; the oracle must agree that nothing is)
        if (pk.sent && pk.count != 625) ++cutPasses;
        sentPoints += pk.sent ? pk.count : 0;
        for (int c = 0; c < 24; ++c) {
            for (int y = 0; y < 24; ++y) {
                const int tris[2][3][2] = {{{c + 1, y}, {c, y}, {c + 1, y + 1}}, {{c + 1, y + 1}, {c, y}, {c, y + 1}}};
                const bool kept = pk.sent && c >= int(r.c0) && c < int(r.c1) && y >= int(r.y0) && y < int(r.y1);
                for (const auto& t : tris) {
                    const bool hidden = Hidden(bowl, t, clip);
                    ++total;
                    oracleHidden += hidden;
                    if (!kept) {
                        ++leftOut;
                        if (vis == 1) CHECK(hidden);
                    }
                }
            }
        }
        if (vis != 1) CHECK(pk.sent && pk.count == 625);
    }
    if (vis == 1) CHECK(cutPasses > poses / 4 && hiddenPasses > 0 && grids > 100);
    else CHECK(cutPasses == 0 && hiddenPasses == 0 && grids == 200);
    std::printf("cut: %u poses, %u cut, %u wholly hidden; triangles %u, hidden by the oracle %u (%.1f%%), left out %u (%.1f%%); points sent %.1f of 625 a pass\n",
                poses, cutPasses, hiddenPasses, total, oracleHidden, 100.0 * oracleHidden / total, leftOut, 100.0 * leftOut / total,
                double(sentPoints) / (poses - hiddenPasses));

    // 3. Host time of a pass on the game's side: the 24 packed strips against the grid (copy + cut + write).
    {
        Shape(bowl, true);
        RandomCamera(3);
        const unsigned reps = 20000;
        uint8_t* const buf = fifo.data();
        auto t0 = std::chrono::steady_clock::now();
        unsigned sink = 0;
        for (unsigned i = 0; i < reps; ++i) {
            uint8_t* p = buf;
            for (unsigned row = 0; row < 24; ++row) {
                *p++ = 0x98; *p++ = 0; *p++ = 50;
                p = port::ocean::Strips<false>::Write(p, bowl, row, 0, 50);
            }
            sink += buf[i % 28872];
        }
        auto t1 = std::chrono::steady_clock::now();
        const auto pass = [&](bool fresh) {
            if (fresh) port::ocean::MeshInvalidate(&bowl);
            __PortGXFifoPtr = buf;
            __PortGXFifoLimit = buf + fifo.size();
            unsigned n = 0;
            port::ocean::Mesh<false>::SubmitWith(
                bowl, camera.view, [&](unsigned count) { n = count; *__PortGXFifoPtr++ = 0x98; *__PortGXFifoPtr++ = count >> 8; *__PortGXFifoPtr++ = count; },
                [](const port::ocean::MeshPoint&, uint32_t) {}, [] {},
                [](port::ptclcull::ClipNow& clip) { return port::ptclcull::ClipFromGx(clip, camera.proj, camera.vp, camera.scis); });
            return n;
        };
        for (unsigned i = 0; i < reps; ++i) sink += pass(true);
        auto t2 = std::chrono::steady_clock::now();
        for (unsigned i = 0; i < reps; ++i) sink += pass(false);
        auto t3 = std::chrono::steady_clock::now();
        // (over many cameras: the cut's cost and yield vary with the view)
        double many = 0;
        unsigned points = 0;
        for (unsigned c = 0; c < 400; ++c) {
            RandomCamera(c);
            auto a = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < 50; ++i) points += pass(true);
            many += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
        }
        const double strips = std::chrono::duration<double, std::micro>(t1 - t0).count() / reps;
        const double grid = std::chrono::duration<double, std::micro>(t2 - t1).count() / reps;
        const double shared = std::chrono::duration<double, std::micro>(t3 - t2).count() / reps;
        std::printf("timing (host, a pass on the game's side): 24 strips %.2f us (28872 bytes); grid, one camera: first pass %.2f us, a later pass of the "
                    "picture %.2f us; 400 cameras: %.2f us, %.0f points a pass (%u)\n", strips, grid, shared, many / 20000, points / 20000.0, sink & 1);
    }
    std::printf("PASS mode 1 vis %d min side %u: %u grids equal to their strips\n", vis, minSide, grids);
    return 0;
}
